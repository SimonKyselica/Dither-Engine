#pragma once

#include <deque>
#include <filesystem>
#include <string>

#include "engine/log.h"

// Collects everything written with engine::Log while it exists.
class Console {
public:
    struct Line {
        engine::LogLevel level;
        std::string text;
        int count = 1; // how often it came in a row
        bool fromBuild = false;
        std::filesystem::path file; // a double-click opens it
    };

    Console();
    ~Console();
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    void Add(engine::LogLevel level, const std::string& text);
    void AddFromBuild(engine::LogLevel level, const std::string& text,
                      const std::filesystem::path& file);
    void Clear() { lines_.clear(); }
    void ClearBuild(); // mistakes that may be fixed by now
    const std::deque<Line>& Lines() const { return lines_; }

private:
    std::deque<Line> lines_;
};
