#include "engine/log.h"

#include <cstdio>
#include <utility>

namespace engine {
namespace {

std::function<void(LogLevel, const std::string&)>& Handler() {
    static std::function<void(LogLevel, const std::string&)> handler;
    return handler;
}

void Write(LogLevel level, const char* label, const std::string& text) {
    std::fprintf(level == LogLevel::Info ? stdout : stderr, "%s%s\n", label, text.c_str());
    if (Handler()) {
        Handler()(level, text);
    }
}

} // namespace

void Log(const std::string& text) {
    Write(LogLevel::Info, "", text);
}

void LogWarning(const std::string& text) {
    Write(LogLevel::Warning, "WARNING: ", text);
}

void LogError(const std::string& text) {
    Write(LogLevel::Error, "ERROR: ", text);
}

void SetLogHandler(std::function<void(LogLevel, const std::string&)> handler) {
    Handler() = std::move(handler);
}

} // namespace engine
