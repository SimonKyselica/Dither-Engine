#include <doctest/doctest.h>

#include <filesystem>
#include <random>
#include <string>

#include "engine/files.h"
#include "engine/model.h"
#include "engine/pack.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

struct Folder {
    fs::path path = fs::temp_directory_path() /
                    fs::path(u8"dither-pack-ž-" + fs::path(std::to_string(std::random_device{}())).u8string());
    ~Folder() {
        ClosePack();
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    fs::path Write(const char* name, const std::string& text) const {
        std::string error;
        REQUIRE_MESSAGE(WriteWholeFile(path / name, text, error), error);
        return path / name;
    }
};

} // namespace

TEST_CASE("files in a pack are read like files in a folder") {
    const Folder folder;
    const std::string binary("a\0b\r\n\xff", 6);
    const fs::path pack = folder.path / "game.data";
    std::string error;
    REQUIRE_MESSAGE(WritePack(pack,
                              {{"scenes/room.scene", folder.Write("one", "hello")},
                               {"textures/Brick.PNG", folder.Write("two", binary)},
                               {"empty.scene", folder.Write("three", "")}},
                              error),
                    error);
    CHECK_FALSE(FileExists("game/scenes/room.scene"));

    REQUIRE_MESSAGE(OpenPack(pack, "game", error), error);
    CHECK(ReadWholeFile("game/scenes/room.scene") == "hello");
    CHECK(ReadWholeFile("game/models/../scenes/room.scene") == "hello");
    CHECK(ReadWholeFile("game/empty.scene") == "");
    CHECK(FileExists("game/empty.scene"));
    CHECK_FALSE(FileExists("game/scenes"));
    CHECK_FALSE(FileExists("game/other.scene"));
    CHECK_FALSE(ReadWholeFile("game/other.scene").has_value());
    // Macs and Windows do not care about capital letters either.
    CHECK(ReadWholeFile("game/Textures/brick.png") == binary);
    // Everything else still comes from the disk.
    CHECK(ReadWholeFile(folder.path / "one") == "hello");
    CHECK_FALSE(FileExists("scenes/room.scene"));

    ClosePack();
    CHECK_FALSE(ReadWholeFile("game/scenes/room.scene").has_value());
}

TEST_CASE("a damaged pack is refused") {
    const Folder folder;
    const fs::path pack = folder.path / "game.data";
    std::string error;
    CHECK_FALSE(OpenPack(pack, "game", error));
    CHECK(error == "The file game.data is missing.");
    CHECK_FALSE(WritePack(pack, {{"a", folder.path / "nothing"}}, error));

    REQUIRE(WritePack(pack, {{"a.scene", folder.Write("a", "0123456789")}}, error));
    const std::string whole = *ReadWholeFile(pack);
    REQUIRE(OpenPack(pack, "game", error));
    ClosePack();
    // However much of the file is missing, and whatever is written over it.
    for (std::size_t size = 0; size < whole.size(); ++size) {
        folder.Write("game.data", whole.substr(0, size));
        CHECK_FALSE(OpenPack(pack, "game", error));
    }
    CHECK(error == "The file game.data is damaged.");
    for (std::size_t at = 0; at < whole.size(); ++at) {
        std::string changed = whole;
        changed[at] = '\xff';
        folder.Write("game.data", changed);
        if (OpenPack(pack, "game", error)) {
            ReadWholeFile("game/a.scene"); // must not crash
        }
    }
}

TEST_CASE("a model in several files can be read from a pack") {
    const fs::path assets = TEST_ASSETS;
    const Folder folder;
    std::vector<PackedFile> files;
    std::vector<std::string> models;
    for (const auto& entry : fs::recursive_directory_iterator(assets)) {
        const std::string name = entry.path().lexically_relative(assets).generic_string();
        if (entry.is_regular_file()) {
            files.push_back({name, entry.path()});
            if (KindOfFile(name) == FileKind::Model) {
                models.push_back(name);
            }
        }
    }
    REQUIRE(models.size() > 2);
    std::string error;
    const fs::path pack = folder.path / "game.data";
    REQUIRE_MESSAGE(WritePack(pack, files, error), error);
    REQUIRE_MESSAGE(OpenPack(pack, "game", error), error);
    for (const std::string& name : models) {
        CAPTURE(name);
        const Model packed = LoadModel("game", name);
        const Model original = LoadModel(assets, name);
        CHECK(packed.error == original.error);
        CHECK(packed.warnings == original.warnings);
        CHECK(packed.meshes.size() == original.meshes.size());
        CHECK(packed.materials.size() == original.materials.size());
        CHECK(packed.textures.size() == original.textures.size());
    }
}
