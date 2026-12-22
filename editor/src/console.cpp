#include "console.h"

namespace {

constexpr std::size_t kMostLines = 2000;

} // namespace

Console::Console() {
    engine::SetLogHandler(
        [this](engine::LogLevel level, const std::string& text) { Add(level, text); });
}

Console::~Console() {
    engine::SetLogHandler(nullptr);
}

void Console::Add(engine::LogLevel level, const std::string& text) {
    // A message written every frame must not push out all the others.
    if (!lines_.empty() && lines_.back().level == level && lines_.back().text == text) {
        ++lines_.back().count;
        return;
    }
    lines_.push_back({.level = level, .text = text, .file = {}});
    if (lines_.size() > kMostLines) {
        lines_.pop_front();
    }
}

void Console::AddFromBuild(engine::LogLevel level, const std::string& text,
                           const std::filesystem::path& file) {
    lines_.push_back({.level = level, .text = text, .fromBuild = true, .file = file});
}

void Console::ClearBuild() {
    std::erase_if(lines_, [](const Line& line) { return line.fromBuild; });
}
