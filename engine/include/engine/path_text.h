#pragma once

#include <filesystem>
#include <string>

namespace engine {

// A path as UTF-8 text, for messages and for ImGui. On Windows path.string()
// fails for letters that are not in the computer's own language.
inline std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

// The same with forward slashes on every system, for names saved in files.
inline std::string GenericPathText(const std::filesystem::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

// The opposite of PathText.
inline std::filesystem::path PathFromText(const std::string& text) {
    return std::u8string(text.begin(), text.end());
}

} // namespace engine
