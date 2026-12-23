#pragma once

#include <filesystem>
#include <string>

// What the runtime wants to know from macOS or Windows.

// The file with all assets. The editor puts it beside the program or, on a Mac, into
// the Resources folder of the app.
std::filesystem::path AssetPack();

// Where the game writes what went wrong. Nobody sees the messages of a program
// without a console, and the folder of the program itself may be protected.
//   Mac:     ~/Library/Logs/<game>.log
//   Windows: %LOCALAPPDATA%\<game>\log.txt
// Empty if there is no such place.
std::filesystem::path LogFile(const std::string& game);
