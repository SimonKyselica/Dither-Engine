#include "engine/asset_library.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

#include "engine/component_types.h"
#include "engine/log.h"
#include "engine/path_text.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

// Changes whenever a file is saved. 0 means that the file does not exist.
using Stamp = std::size_t;

Stamp Combine(Stamp a, Stamp b) {
    return a ^ (b + 0x9e3779b97f4a7c15ull + (a << 6) + (a >> 2));
}

Stamp StampOf(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    if (error) {
        return 0;
    }
    const auto size = fs::file_size(file, error);
    if (error) {
        return 0;
    }
    const Stamp stamp = Combine(static_cast<Stamp>(time.time_since_epoch().count()),
                                static_cast<Stamp>(size));
    return stamp != 0 ? stamp : 1;
}

struct LoadedModel {
    std::unique_ptr<World> world;
    Skeleton skeleton;
    AssetLibrary::ModelInfo info;
    std::vector<AssetId> meshes;
    std::vector<AssetId> materials;
    std::vector<AssetId> textures;
};

// A file that was read, or that something wanted to read.
struct KnownFile {
    std::vector<fs::path> companions; // a change to one of these counts too
    Stamp read = 0;                   // the version that was read
    Stamp seen = 0;                   // the version during the last look
    bool changed = false;
};

} // namespace

struct AssetLibrary::Impl {
    Impl(AssetLibrary& l, Renderer& r) : library(l), renderer(r) {}

    AssetLibrary& library;
    Renderer& renderer;
    fs::path project;
    std::array<std::vector<AssetId>, 7> files; // one list for each FileKind
    std::map<AssetId, KnownFile> known;
    std::unordered_map<AssetId, LoadedModel> models;
    std::unordered_map<AssetId, std::unique_ptr<World>> prefabs;
    std::vector<AssetId> opening; // finds prefabs that contain themselves

    fs::path PathOf(AssetId file) const { return project / PathFromText(AssetName(file)); }

    static std::string SettingsName(AssetId model) { return AssetName(model) + ".import"; }

    Stamp CurrentStamp(AssetId file, const KnownFile& state) const {
        const Stamp own = StampOf(PathOf(file));
        if (own == 0) {
            return 0;
        }
        Stamp stamp = own;
        for (const fs::path& companion : state.companions) {
            stamp = Combine(stamp, StampOf(companion));
        }
        return stamp;
    }

    // "models/room.glb#Door" is inside "models/room.glb".
    static AssetId FileOf(AssetId asset) {
        const std::string& name = AssetName(asset);
        for (std::size_t mark = name.find('#'); mark != std::string::npos;
             mark = name.find('#', mark + 1)) {
            const std::string file = name.substr(0, mark);
            if (KindOfFile(file) == FileKind::Model) {
                return Asset(file);
            }
        }
        return asset;
    }

    void ListFiles();
    void Read(AssetId file);
    void ReadPicture(AssetId file);
    void ReadMaterial(AssetId file);
    void ReadModel(AssetId file, KnownFile& state);
    void ForgetModel(LoadedModel& model, const Model* replacement);
    std::unique_ptr<World> ReadPrefab(AssetId file);
};

AssetLibrary::AssetLibrary(Renderer& renderer) : impl_(std::make_unique<Impl>(*this, renderer)) {
    renderer.SetLoader([this](AssetId asset) { Load(asset); });
}

AssetLibrary::~AssetLibrary() {
    impl_->renderer.SetLoader(nullptr);
}

void AssetLibrary::Open(const fs::path& project) {
    // Forget the project before. Two projects can have files with the same name.
    for (auto& [file, model] : impl_->models) {
        impl_->ForgetModel(model, nullptr);
    }
    for (const auto& [file, state] : impl_->known) {
        impl_->renderer.RemoveTexture(file);
        impl_->renderer.RemoveMaterial(file);
    }
    impl_->models.clear();
    impl_->prefabs.clear();
    impl_->known.clear();
    impl_->project = project;
    impl_->ListFiles();
}

const std::vector<AssetId>& AssetLibrary::Files(FileKind kind) const {
    return impl_->files[static_cast<std::size_t>(kind)];
}

fs::path AssetLibrary::PathOf(AssetId file) const {
    return impl_->PathOf(file);
}

fs::path AssetLibrary::SettingsFileOf(AssetId model) const {
    return impl_->project / PathFromText(Impl::SettingsName(model));
}

AssetId AssetLibrary::NameOf(const fs::path& file) const {
    const fs::path relative =
        file.lexically_normal().lexically_relative(impl_->project.lexically_normal());
    if (relative.empty() || *relative.begin() == ".." || relative == ".") {
        return AssetId::None;
    }
    return Asset(GenericPathText(relative));
}

void AssetLibrary::Load(AssetId asset) {
    const AssetId file = Impl::FileOf(asset);
    const FileKind kind = KindOfFile(AssetName(file));
    if (kind == FileKind::Other || kind == FileKind::Scene || impl_->project.empty() ||
        impl_->known.contains(file)) {
        return;
    }
    impl_->Read(file);
}

World* AssetLibrary::FindPrefab(AssetId prefab) {
    const FileKind kind = KindOfFile(AssetName(prefab));
    if (kind == FileKind::Model) {
        Load(prefab);
        const auto found = impl_->models.find(prefab);
        return found != impl_->models.end() ? found->second.world.get() : nullptr;
    }
    if (kind != FileKind::Prefab || impl_->project.empty()) {
        return nullptr;
    }
    if (const auto found = impl_->prefabs.find(prefab); found != impl_->prefabs.end()) {
        return found->second.get();
    }
    auto& opening = impl_->opening;
    if (std::find(opening.begin(), opening.end(), prefab) != opening.end()) {
        LogError(AssetName(prefab) + " contains itself, so that part is left out.");
        return nullptr;
    }
    opening.push_back(prefab);
    std::unique_ptr<World> world = impl_->ReadPrefab(prefab);
    opening.pop_back();
    return (impl_->prefabs[prefab] = std::move(world)).get();
}

const Skeleton* AssetLibrary::FindSkeleton(AssetId mesh) {
    Load(mesh);
    const auto found = impl_->models.find(Impl::FileOf(mesh));
    return found != impl_->models.end() && !found->second.skeleton.bones.empty()
               ? &found->second.skeleton
               : nullptr;
}

std::optional<std::string> AssetLibrary::ReadSound(AssetId file) {
    Load(file); // from now on, FindChanges looks after it
    return ReadWholeFile(PathOf(file));
}

const AssetLibrary::ModelInfo* AssetLibrary::InfoAbout(AssetId model) {
    Load(model);
    const auto found = impl_->models.find(model);
    return found != impl_->models.end() ? &found->second.info : nullptr;
}

bool AssetLibrary::FindChanges() {
    impl_->ListFiles();
    bool changed = false;
    for (auto& [file, state] : impl_->known) {
        const Stamp now = impl_->CurrentStamp(file, state);
        // Wait until the file stays the same for two looks. Until then, another
        // program may still be writing it.
        state.changed = now != state.read && now == state.seen;
        state.seen = now;
        changed = changed || state.changed;
    }
    return changed;
}

std::vector<AssetId> AssetLibrary::Reload() {
    std::vector<AssetId> changed;
    for (const auto& [file, state] : impl_->known) {
        if (state.changed) {
            changed.push_back(file);
        }
    }
    for (const AssetId file : changed) {
        ReloadNow(file);
    }
    return changed;
}

void AssetLibrary::ReloadNow(AssetId file) {
    const FileKind kind = KindOfFile(AssetName(file));
    if (kind == FileKind::Model || kind == FileKind::Prefab) {
        // A prefab can contain other prefabs and models. Reading them all again is
        // quick, and it happens only when they are needed.
        impl_->prefabs.clear();
    }
    impl_->Read(file);
}

// --- Reading ----------------------------------------------------------------

void AssetLibrary::Impl::ListFiles() {
    for (std::vector<AssetId>& list : files) {
        list.clear();
    }
    std::error_code error;
    fs::recursive_directory_iterator entry(
        project, fs::directory_options::skip_permission_denied, error);
    for (const fs::recursive_directory_iterator end; !error && entry != end;
         entry.increment(error)) {
        const std::string name = PathText(entry->path().filename());
        std::error_code ignored;
        // The build folder is full of files, but none of them are ours.
        if (name.starts_with('.') || (entry.depth() == 0 && name == "build")) {
            if (entry->is_directory(ignored)) {
                entry.disable_recursion_pending();
            }
            continue;
        }
        const FileKind kind = KindOfFile(name);
        if (kind != FileKind::Other && entry->is_regular_file(ignored)) {
            files[static_cast<std::size_t>(kind)].push_back(
                Asset(GenericPathText(entry->path().lexically_relative(project))));
        }
    }
    for (std::vector<AssetId>& list : files) {
        std::sort(list.begin(), list.end(),
                  [](AssetId a, AssetId b) { return AssetName(a) < AssetName(b); });
    }
}

void AssetLibrary::Impl::Read(AssetId file) {
    KnownFile& state = known[file];
    state.companions.clear();
    const Stamp before = StampOf(PathOf(file));
    switch (KindOfFile(AssetName(file))) {
    case FileKind::Picture:
        ReadPicture(file);
        break;
    case FileKind::Material:
        ReadMaterial(file);
        break;
    case FileKind::Model:
        ReadModel(file, state);
        break;
    default:
        break; // prefabs are read in FindPrefab, and sounds in ReadSound
    }
    state.read = state.seen = CurrentStamp(file, state);
    if (StampOf(PathOf(file)) != before) {
        state.read = 0; // it was saved while we were reading, so read it once more
    }
    state.changed = false;
}

void AssetLibrary::Impl::ReadPicture(AssetId file) {
    const auto bytes = ReadWholeFile(PathOf(file));
    if (!bytes) {
        renderer.RemoveTexture(file);
        return;
    }
    std::string error;
    if (auto image = DecodeImage(*bytes, error)) {
        renderer.SetTexture(file, std::move(*image));
    } else {
        LogError(AssetName(file) + ": " + error);
    }
}

void AssetLibrary::Impl::ReadMaterial(AssetId file) {
    const auto text = ReadWholeFile(PathOf(file));
    if (!text) {
        renderer.RemoveMaterial(file);
        return;
    }
    Material material;
    const std::string problem = FieldsFromText(*text, MaterialFields(), &material);
    if (!problem.empty()) {
        LogWarning(AssetName(file) + ": " + problem);
    }
    renderer.SetMaterial(file, material);
}

void AssetLibrary::Impl::ForgetModel(LoadedModel& model, const Model* replacement) {
    // Parts with the same name are replaced and not removed, so that a game that
    // is being played keeps showing them.
    const auto stays = [replacement](AssetId id, auto idsOf) {
        const auto& list = idsOf(*replacement);
        return std::any_of(list.begin(), list.end(), [id](const auto& item) {
            if constexpr (requires { item.id; }) {
                return item.id == id;
            } else {
                return item.first == id;
            }
        });
    };
    for (const AssetId id : model.meshes) {
        if (!replacement || !stays(id, [](const Model& m) -> auto& { return m.meshes; })) {
            renderer.RemoveMesh(id);
        }
    }
    for (const AssetId id : model.materials) {
        if (!replacement || !stays(id, [](const Model& m) -> auto& { return m.materials; })) {
            renderer.RemoveMaterial(id);
        }
    }
    for (const AssetId id : model.textures) {
        if (!replacement || !stays(id, [](const Model& m) -> auto& { return m.textures; })) {
            renderer.RemoveTexture(id);
        }
    }
}

void AssetLibrary::Impl::ReadModel(AssetId file, KnownFile& state) {
    LoadedModel loaded;
    const fs::path settingsFile = project / PathFromText(SettingsName(file));
    if (const auto text = ReadWholeFile(settingsFile)) {
        const std::string problem =
            FieldsFromText(*text, ModelSettingsFields(), &loaded.info.settings);
        if (!problem.empty()) {
            LogWarning(SettingsName(file) + ": " + problem);
        }
    }
    const auto old = models.find(file);
    if (!FileExists(PathOf(file))) {
        if (old != models.end()) {
            ForgetModel(old->second, nullptr);
            models.erase(old);
        }
        return; // the scene says that it is missing
    }

    Model model = LoadModel(project, AssetName(file), loaded.info.settings);
    state.companions = model.companions;
    state.companions.push_back(settingsFile);
    if (!model.error.empty()) {
        // The old version stays, so a failed export does not empty the room.
        LogError(AssetName(file) + ": " + model.error);
        return;
    }
    for (const std::string& warning : model.warnings) {
        LogWarning(AssetName(file) + ": " + warning);
    }
    if (old != models.end()) {
        ForgetModel(old->second, &model);
    }
    for (auto& [id, image] : model.textures) {
        renderer.SetTexture(id, std::move(image));
        loaded.textures.push_back(id);
    }
    for (const auto& [id, material] : model.materials) {
        renderer.SetMaterial(id, material);
        loaded.materials.push_back(id);
    }
    for (const Model::Mesh& mesh : model.meshes) {
        if (!mesh.parts.empty() && renderer.SetMesh(mesh.id, mesh.parts)) {
            loaded.meshes.push_back(mesh.id);
        }
        for (const MeshPart& part : mesh.parts) {
            loaded.info.triangles += static_cast<int>(part.data.indices.size() / 3);
        }
    }
    loaded.info.objects = static_cast<int>(model.world->View<MeshRenderer>().size());
    loaded.info.materials = static_cast<int>(loaded.materials.size());
    loaded.info.pictures = static_cast<int>(loaded.textures.size());
    for (const Animation& animation : model.skeleton.animations) {
        loaded.info.animations.push_back({animation.name, animation.length});
    }
    loaded.skeleton = std::move(model.skeleton);
    loaded.world = std::move(model.world);
    AssignPrefabKeys(*loaded.world);
    models[file] = std::move(loaded);
}

std::unique_ptr<World> AssetLibrary::Impl::ReadPrefab(AssetId file) {
    KnownFile& state = known[file];
    state.read = state.seen = CurrentStamp(file, state);
    const auto text = ReadWholeFile(PathOf(file));
    if (!text) {
        return nullptr;
    }
    auto world = std::make_unique<World>();
    world->prefabs = &library; // for the prefabs inside this one
    const SceneLoadResult result = PrefabFromText(*text, *world);
    for (const std::string& warning : result.warnings) {
        LogWarning(AssetName(file) + ": " + warning);
    }
    if (!result.Ok()) {
        LogError(AssetName(file) + ": " + result.error);
        return nullptr;
    }
    AssignPrefabKeys(*world);
    return world;
}

} // namespace engine
