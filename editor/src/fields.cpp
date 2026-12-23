#include "fields.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>

#include "imgui.h"
#include "imgui_stdlib.h"

#include "engine/animation.h"
#include "engine/files.h"

#include "drag_and_drop.h"

using namespace engine;

namespace {

constexpr ImVec4 kChangedColor{1.0f, 0.75f, 0.35f, 1.0f};

bool IsUsable(const Editor& editor, AssetId id, FieldKind kind) {
    const Renderer& renderer = editor.renderer;
    switch (kind) {
    case FieldKind::Mesh:
        return renderer.HasMesh(id);
    case FieldKind::Material:
        return renderer.FindMaterial(id) || renderer.HasTexture(id);
    case FieldKind::Sound: {
        const auto& sounds = editor.library.Files(FileKind::Sound);
        return std::find(sounds.begin(), sounds.end(), id) != sounds.end();
    }
    default:
        return renderer.HasTexture(id);
    }
}

bool DrawChoices(const std::vector<AssetId>& choices, AssetId& value) {
    bool changed = false;
    for (const AssetId id : choices) {
        if (ImGui::Selectable(AssetName(id).c_str(), id == value)) {
            value = id;
            changed = true;
        }
    }
    return changed;
}

// The files of these kinds can be dropped on a field.
std::initializer_list<FileKind> FilesFor(FieldKind kind) {
    static constexpr std::initializer_list<FileKind> kLooks = {FileKind::Material,
                                                               FileKind::Picture};
    static constexpr std::initializer_list<FileKind> kPictures = {FileKind::Picture};
    static constexpr std::initializer_list<FileKind> kSounds = {FileKind::Sound};
    return kind == FieldKind::Material ? kLooks : kind == FieldKind::Sound ? kSounds : kPictures;
}

// A list of meshes, materials, pictures or sounds. Files can also be dropped on it.
bool DrawAssetField(Editor& editor, const char* label, AssetId& value, FieldKind kind) {
    const char* none = kind == FieldKind::Material ? "From the model" : "None";
    std::string current = value == AssetId::None ? none : AssetName(value);
    if (value != AssetId::None) {
        editor.library.Load(value);
        if (!IsUsable(editor, value, kind)) {
            current += " (missing)";
        }
    }
    bool changed = false;
    if (ImGui::BeginCombo(label, current.c_str())) {
        if (ImGui::Selectable(none, value == AssetId::None)) {
            value = AssetId::None;
            changed = true;
        }
        if (kind != FieldKind::Mesh) {
            for (const FileKind files : FilesFor(kind)) {
                changed |= DrawChoices(editor.library.Files(files), value);
            }
        }
        // Everything that is not a file of its own, such as the parts of a model.
        std::vector<AssetId> parts;
        for (std::size_t i = 1; i < AssetIdLimit(); ++i) {
            const auto id = static_cast<AssetId>(i);
            if (KindOfFile(AssetName(id)) == FileKind::Other &&
                IsUsable(editor, id, kind)) {
                parts.push_back(id);
            }
        }
        changed |= DrawChoices(parts, value);
        ImGui::EndCombo();
    }
    if (kind != FieldKind::Mesh && ImGui::BeginDragDropTarget()) {
        bool dropped = false;
        const AssetId file = AcceptFile(FilesFor(kind), dropped);
        if (dropped) {
            value = file;
            changed = true;
        }
        ImGui::EndDragDropTarget();
    }
    return changed;
}

// A list of the animations that the model of the selected object has.
bool DrawAnimationField(Editor& editor, const char* label, std::string& value) {
    const Skeleton* skeleton = SkeletonOf(editor.world, editor.selected, [&editor](AssetId mesh) {
        return editor.library.FindSkeleton(mesh);
    });
    std::string current = value.empty() ? "None" : value;
    if (!value.empty() && !(skeleton && skeleton->Find(value))) {
        current += " (missing)";
    }
    bool changed = false;
    if (ImGui::BeginCombo(label, current.c_str())) {
        if (ImGui::Selectable("None", value.empty())) {
            value.clear();
            changed = true;
        }
        for (std::size_t i = 0; skeleton && i < skeleton->animations.size(); ++i) {
            const std::string& name = skeleton->animations[i].name;
            if (ImGui::Selectable(name.c_str(), name == value)) {
                value = name;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool DrawValue(Editor& editor, const Field& field, FieldValue& value) {
    const std::string label = Label(field.name);
    switch (field.kind) {
    case FieldKind::Bool:
        return ImGui::Checkbox(label.c_str(), &std::get<bool>(value));
    case FieldKind::Float:
        return ImGui::DragFloat(label.c_str(), &std::get<float>(value), field.dragSpeed,
                                field.minimum, field.maximum, "%.3f",
                                ImGuiSliderFlags_ClampOnInput);
    case FieldKind::Integer:
        return ImGui::DragInt(label.c_str(), &std::get<int>(value), 0.1f,
                              static_cast<int>(field.minimum), static_cast<int>(field.maximum),
                              "%d", ImGuiSliderFlags_ClampOnInput);
    case FieldKind::Text:
        return ImGui::InputText(label.c_str(), &std::get<std::string>(value));
    case FieldKind::Vector:
        return ImGui::DragFloat3(label.c_str(), &std::get<Vec3>(value).x, field.dragSpeed);
    case FieldKind::Color:
        return ImGui::ColorEdit3(label.c_str(), &std::get<Vec3>(value).x,
                                 ImGuiColorEditFlags_NoOptions); // right-click is used below
    case FieldKind::Choice: {
        int& choice = std::get<int>(value);
        bool changed = false;
        if (ImGui::BeginCombo(label.c_str(),
                              field.choices[static_cast<std::size_t>(choice)].c_str())) {
            for (std::size_t i = 0; i < field.choices.size(); ++i) {
                const int index = static_cast<int>(i);
                if (ImGui::Selectable(field.choices[i].c_str(), index == choice)) {
                    choice = index;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }
    case FieldKind::Animation:
        return DrawAnimationField(editor, label.c_str(), std::get<std::string>(value));
    case FieldKind::Mesh:
    case FieldKind::Material:
    case FieldKind::Texture:
    case FieldKind::Sound:
        return DrawAssetField(editor, label.c_str(), std::get<AssetId>(value), field.kind);
    }
    return false;
}

} // namespace

std::string Label(const std::string& name) {
    std::string label;
    for (const char letter : name) {
        const auto code = static_cast<unsigned char>(letter);
        if (label.empty()) {
            label += static_cast<char>(std::toupper(code));
        } else if (std::isupper(code)) {
            label += ' ';
            label += static_cast<char>(std::tolower(code));
        } else {
            label += letter;
        }
    }
    return label;
}

bool DrawFields(Editor& editor, const std::vector<Field>& fields, void* object,
                const void* original) {
    bool anyChanged = false;
    ImGui::PushItemWidth(-110.0f); // leaves room for the labels
    for (const Field& field : fields) {
        if (field.isUsed && !field.isUsed(object)) {
            continue;
        }
        FieldValue value = field.get(object);
        const bool differs = original && value != field.get(original);
        if (differs) {
            ImGui::PushStyleColor(ImGuiCol_Text, kChangedColor);
        }
        bool changed = DrawValue(editor, field, value);
        if (differs) {
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("Different from the file it was copied from.\n"
                                  "Right-click to use the value of the file again.");
            if (ImGui::BeginPopupContextItem(field.name.c_str())) {
                if (ImGui::MenuItem("Use the value of the file")) {
                    value = field.get(original);
                    changed = true;
                }
                ImGui::EndPopup();
            }
        }
        if (changed) {
            field.set(object, value);
            anyChanged = true;
        }
    }
    ImGui::PopItemWidth();
    return anyChanged;
}
