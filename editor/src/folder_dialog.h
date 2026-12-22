#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "background_process.h"

// Asks for a folder with the dialog of macOS or Windows.
class FolderDialog {
public:
    void Open(const std::string& question);

    // Call once per frame. Returns the folder once, after the user chose one.
    std::optional<std::filesystem::path> TakeResult();

private:
    Process process_; // only on a Mac, where a small system program shows the dialog
    bool waiting_ = false;
    std::optional<std::filesystem::path> result_;
};
