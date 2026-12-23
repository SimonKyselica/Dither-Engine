// What a pack looks like, with all numbers in the order that PCs and Macs use:
//
//   "DITHERPK", then the version and the number of files, 4 bytes each
//   for every file: the length of its name (4 bytes), the name, and where its
//   contents start and how long they are (8 bytes each)
//   the contents, one after the other

#include "engine/pack.h"

#include <algorithm>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>

#include "engine/files.h"
#include "engine/path_text.h"
#include "open_pack.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

constexpr std::string_view kMark = "DITHERPK";
constexpr std::uint32_t kPackVersion = 1;

std::optional<Pack>& Current() {
    static std::optional<Pack> pack;
    return pack;
}

template <typename Number>
void AddNumber(std::string& text, Number number) {
    for (std::size_t i = 0; i < sizeof(Number); ++i) {
        text += static_cast<char>((number >> (i * 8)) & 0xff);
    }
}

template <typename Number>
bool ReadNumber(std::istream& stream, Number& number) {
    unsigned char bytes[sizeof(Number)] = {};
    if (!stream.read(reinterpret_cast<char*>(bytes), sizeof(bytes))) {
        return false;
    }
    number = 0;
    for (std::size_t i = 0; i < sizeof(Number); ++i) {
        number |= static_cast<Number>(bytes[i]) << (i * 8);
    }
    return true;
}

// Macs and Windows do not care about capital letters in the names of files. A game
// that works in the editor must not stop working because of them.
std::string SmallLetters(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    return text;
}

bool ReadList(std::istream& stream, std::uint64_t size, Pack& pack) {
    std::string mark(kMark.size(), '\0');
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!stream.read(mark.data(), static_cast<std::streamsize>(mark.size())) || mark != kMark ||
        !ReadNumber(stream, version) || version != kPackVersion || !ReadNumber(stream, count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t length = 0;
        if (!ReadNumber(stream, length) || length > size) {
            return false;
        }
        std::string name(length, '\0');
        Pack::Place place;
        if (!stream.read(name.data(), length) || !ReadNumber(stream, place.start) ||
            !ReadNumber(stream, place.size) || place.start > size ||
            place.size > size - place.start) {
            return false;
        }
        pack.places[SmallLetters(std::move(name))] = place;
    }
    return true;
}

} // namespace

const Pack::Place* Pack::Find(const std::string& name) const {
    const auto found = places.find(SmallLetters(name));
    return found != places.end() ? &found->second : nullptr;
}

std::optional<std::string> Pack::Read(const std::string& name) const {
    const Place* place = Find(name);
    std::ifstream stream(file, std::ios::binary);
    if (!place || !stream.seekg(static_cast<std::streamoff>(place->start))) {
        return std::nullopt;
    }
    std::string contents(static_cast<std::size_t>(place->size), '\0');
    if (!stream.read(contents.data(), static_cast<std::streamsize>(contents.size()))) {
        return std::nullopt;
    }
    return contents;
}

const Pack* PackAround(const fs::path& file, std::string& name) {
    const auto& pack = Current();
    if (!pack) {
        return nullptr;
    }
    const fs::path relative = file.lexically_normal().lexically_relative(pack->folder);
    if (relative.empty() || *relative.begin() == "..") {
        return nullptr;
    }
    name = GenericPathText(relative);
    return &*pack;
}

bool WritePack(const fs::path& pack, const std::vector<PackedFile>& files, std::string& error) {
    std::vector<std::uint64_t> sizes;
    std::uint64_t start = kMark.size() + 8;
    for (const PackedFile& file : files) {
        std::error_code problem;
        sizes.push_back(fs::file_size(file.from, problem));
        if (problem) {
            error = "Cannot read " + PathText(file.from) + ": " + problem.message();
            return false;
        }
        start += 4 + file.name.size() + 16;
    }

    std::string list(kMark);
    AddNumber(list, kPackVersion);
    AddNumber(list, static_cast<std::uint32_t>(files.size()));
    for (std::size_t i = 0; i < files.size(); ++i) {
        AddNumber(list, static_cast<std::uint32_t>(files[i].name.size()));
        list += files[i].name;
        AddNumber(list, start);
        AddNumber(list, sizes[i]);
        start += sizes[i];
    }

    std::error_code ignored;
    fs::create_directories(pack.parent_path(), ignored); // writing reports the problem
    std::ofstream stream(pack, std::ios::binary | std::ios::trunc);
    stream.write(list.data(), static_cast<std::streamsize>(list.size()));
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto contents = ReadWholeFile(files[i].from);
        if (!contents || contents->size() != sizes[i]) {
            error = PathText(files[i].from) + " changed at the same time. Try again.";
            return false;
        }
        stream.write(contents->data(), static_cast<std::streamsize>(contents->size()));
    }
    stream.close();
    if (!stream) {
        error = "Cannot write to " + PathText(pack);
        return false;
    }
    error.clear();
    return true;
}

bool OpenPack(const fs::path& pack, const fs::path& folder, std::string& error) {
    ClosePack();
    std::error_code problem;
    const std::uint64_t size = fs::file_size(pack, problem);
    std::ifstream stream(pack, std::ios::binary);
    if (problem || !stream) {
        error = "The file " + PathText(pack.filename()) + " is missing.";
        return false;
    }
    Pack opened{.file = pack, .folder = folder.lexically_normal(), .places = {}};
    if (!ReadList(stream, size, opened)) {
        error = "The file " + PathText(pack.filename()) + " is damaged.";
        return false;
    }
    Current() = std::move(opened);
    error.clear();
    return true;
}

void ClosePack() {
    Current().reset();
}

} // namespace engine
