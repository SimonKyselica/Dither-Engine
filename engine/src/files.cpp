#include "engine/files.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "engine/path_text.h"
#include "open_pack.h"

namespace fs = std::filesystem;

namespace engine {

FileKind KindOfFile(std::string_view name) {
    constexpr std::pair<std::string_view, FileKind> kKinds[] = {
        {".png", FileKind::Picture},       {".jpg", FileKind::Picture},
        {".jpeg", FileKind::Picture},      {".tga", FileKind::Picture},
        {".bmp", FileKind::Picture},       {".material", FileKind::Material},
        {".glb", FileKind::Model},         {".gltf", FileKind::Model},
        {".obj", FileKind::Model},         {".prefab", FileKind::Prefab},
        {".scene", FileKind::Scene},       {".wav", FileKind::Sound},
        {".ogg", FileKind::Sound},         {".mp3", FileKind::Sound},
    };
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto& [ending, kind] : kKinds) {
        if (lower.ends_with(ending)) {
            return kind;
        }
    }
    return FileKind::Other;
}

bool FileExists(const fs::path& file) {
    std::string name;
    if (const Pack* pack = PackAround(file, name)) {
        return pack->Find(name) != nullptr;
    }
    std::error_code ignored;
    return fs::is_regular_file(file, ignored);
}

std::optional<std::string> ReadWholeFile(const fs::path& file) {
    std::string name;
    if (const Pack* pack = PackAround(file, name)) {
        return pack->Read(name);
    }
    std::ifstream stream(file, std::ios::binary);
    std::error_code ignored;
    // On a Mac, a folder can be opened like a file.
    if (!stream || fs::is_directory(file, ignored)) {
        return std::nullopt;
    }
    return std::string{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

bool WriteWholeFile(const fs::path& file, std::string_view contents, std::string& error) {
    std::error_code code;
    fs::create_directories(file.parent_path(), code); // writing reports the problem
    // Write a second file first and then swap them.
    fs::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        stream.close();
        if (!stream) {
            error = "Cannot write to " + PathText(temporary);
            fs::remove(temporary, code);
            return false;
        }
    }
    fs::rename(temporary, file, code);
    if (code) {
        error = "Cannot replace " + PathText(file) + ": " + code.message();
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
    error.clear();
    return true;
}

} // namespace engine
