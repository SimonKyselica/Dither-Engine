#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "engine/api.h"

namespace engine {

// A pack is one file that contains many others: everything an exported game needs.

struct PackedFile {
    std::string name;           // inside the pack, such as "textures/brick.png"
    std::filesystem::path from; // the file to copy
};

// Writes a new pack. Returns false and explains why if that is not possible.
ENGINE_API bool WritePack(const std::filesystem::path& pack, const std::vector<PackedFile>& files,
                          std::string& error);

// From now on, ReadWholeFile and FileExists find the files of the pack in this folder.
// The folder does not have to exist. If it does, nobody looks into it any more.
ENGINE_API bool OpenPack(const std::filesystem::path& pack, const std::filesystem::path& folder,
                         std::string& error);
ENGINE_API void ClosePack();

} // namespace engine
