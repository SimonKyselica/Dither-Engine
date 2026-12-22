#pragma once

#include <functional>
#include <string>

#include "engine/api.h"

namespace engine {

enum class LogLevel { Info, Warning, Error };

// Writes a line to the editor's Console, and to the terminal:
//   engine::Log("Doors open: " + std::to_string(count));
ENGINE_API void Log(const std::string& text);
ENGINE_API void LogWarning(const std::string& text);
ENGINE_API void LogError(const std::string& text);

// Sends every line to this function as well. The editor uses it to fill its
// Console. Pass nullptr to stop.
ENGINE_API void SetLogHandler(std::function<void(LogLevel, const std::string&)> handler);

} // namespace engine
