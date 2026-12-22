#pragma once

#include <deque>
#include <string>

#include "engine/log.h"

// Collects everything written with engine::Log while it exists.
class Console {
public:
    struct Line {
        engine::LogLevel level;
        std::string text;
        int count = 1; // how often it came in a row
    };

    Console();
    ~Console();
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    void Add(engine::LogLevel level, const std::string& text);
    void Clear() { lines_.clear(); }
    const std::deque<Line>& Lines() const { return lines_; }

private:
    std::deque<Line> lines_;
};
