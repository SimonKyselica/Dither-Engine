#include "folder_dialog.h"

#include <utility>

#include "engine/log.h"
#include "engine/path_text.h"

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
    #include <objbase.h>
    #include <shobjidl.h>
#endif

namespace fs = std::filesystem;

#if defined(_WIN32)

void FolderDialog::Open(const std::string& question) {
    const HRESULT started = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(engine::PathFromText(question).c_str());
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->Show(GetActiveWindow())) && SUCCEEDED(dialog->GetResult(&item))) {
            wchar_t* path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result_ = fs::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
        dialog->Release();
    } else {
        engine::LogError("Windows cannot show the folder dialog. Type the path instead.");
    }
    if (SUCCEEDED(started)) {
        CoUninitialize();
    }
}

std::optional<fs::path> FolderDialog::TakeResult() {
    return std::exchange(result_, std::nullopt);
}

#else

void FolderDialog::Open(const std::string& question) {
    if (waiting_) {
        return; // it is already open
    }
    std::string error;
    waiting_ = process_.Start({"/usr/bin/osascript", "-e", "activate", "-e",
                               "POSIX path of (choose folder with prompt \"" + question + "\")"},
                              error);
    if (!waiting_) {
        engine::LogError(error + " Type the path instead.");
    }
}

std::optional<fs::path> FolderDialog::TakeResult() {
    if (!waiting_ || process_.IsRunning()) {
        return std::nullopt;
    }
    waiting_ = false;
    const auto lines = process_.TakeLines();
    if (process_.ExitCode() != 0 || lines.empty()) {
        return std::nullopt; // Cancel
    }
    std::string path = lines.front();
    if (path.size() > 1 && path.ends_with('/')) {
        path.pop_back();
    }
    return engine::PathFromText(path);
}

#endif
