#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace engine {

// The pack that OpenPack opened. Only the list of its files is in memory.
struct Pack {
    struct Place {
        std::uint64_t start = 0;
        std::uint64_t size = 0;
    };
    std::filesystem::path file;
    std::filesystem::path folder;
    std::map<std::string, Place> places; // by name, in small letters

    const Place* Find(const std::string& name) const;
    std::optional<std::string> Read(const std::string& name) const;
};

// Returns nullptr if the file is not in the folder of an open pack. Otherwise `name`
// becomes the name that it has, or would have, inside the pack.
const Pack* PackAround(const std::filesystem::path& file, std::string& name);

} // namespace engine
