#include "engine/game_module.h"

#include "engine/path_text.h"

#include <system_error>

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#else
    #include <dlfcn.h>
    #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace engine {
namespace {

// The same four operations for each system.
#if defined(_WIN32)

void* OpenLibrary(const fs::path& path) {
    return LoadLibraryW(path.c_str());
}
void CloseLibrary(void* handle) {
    FreeLibrary(static_cast<HMODULE>(handle));
}
void* FindFunction(void* handle, const char* name) {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), name));
}
std::string LastLibraryError() {
    const DWORD code = GetLastError();
    return std::system_category().message(static_cast<int>(code));
}
unsigned long ProcessId() {
    return GetCurrentProcessId();
}

#else

void* OpenLibrary(const fs::path& path) {
    return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
}
void CloseLibrary(void* handle) {
    dlclose(handle);
}
void* FindFunction(void* handle, const char* name) {
    return dlsym(handle, name);
}
std::string LastLibraryError() {
    const char* message = dlerror();
    return message ? message : "unknown error";
}
unsigned long ProcessId() {
    return static_cast<unsigned long>(getpid());
}

#endif

// We load a copy, never the original. Windows locks a loaded DLL, so the
// compiler could not replace it. macOS may also return the old library if the
// same file is opened twice. A new name each time avoids both problems.
fs::path MakeCopyPath(const fs::path& library) {
    static int counter = 0;
    const std::string suffix =
        "-" + std::to_string(ProcessId()) + "-" + std::to_string(++counter);
    fs::path name = library.stem();
    name += suffix;
    name += library.extension();
    return fs::temp_directory_path() / "dither-engine" / name;
}

} // namespace

GameModule::~GameModule() {
    Unload();
}

bool GameModule::Load(const fs::path& library, std::string& error) {
    Unload();

    std::error_code code;
    source_ = library;
    sourceTime_ = fs::last_write_time(library, code);
    if (code) {
        error = "Cannot find game library: " + PathText(library);
        return false;
    }

    loadedCopy_ = MakeCopyPath(library);
    fs::create_directories(loadedCopy_.parent_path(), code);
    fs::copy_file(library, loadedCopy_, fs::copy_options::overwrite_existing, code);
    if (code) {
        error = "Cannot copy game library: " + code.message();
        Unload();
        return false;
    }

    handle_ = OpenLibrary(loadedCopy_);
    if (!handle_) {
        error = "Cannot load game library: " + LastLibraryError();
        Unload();
        return false;
    }

    const auto version =
        reinterpret_cast<int (*)()>(FindFunction(handle_, "EngineGameApiVersion"));
    create_ = reinterpret_cast<Game* (*)()>(FindFunction(handle_, "EngineCreateGame"));
    destroy_ = reinterpret_cast<void (*)(Game*)>(FindFunction(handle_, "EngineDestroyGame"));
    if (!version || !create_ || !destroy_) {
        error = "This library has no ENGINE_GAME(...) line, so it is not a game.";
        Unload();
        return false;
    }
    if (version() != kGameApiVersion) {
        error = "This game was built for a different engine version. Rebuild it.";
        Unload();
        return false;
    }

    game_ = create_();
    error.clear();
    return true;
}

void GameModule::RestartGame() {
    if (game_) {
        destroy_(game_);
        game_ = create_();
    }
}

void GameModule::Unload() {
    // The game object must go first: its code is inside the library.
    if (game_) {
        destroy_(game_);
        game_ = nullptr;
    }
    create_ = nullptr;
    destroy_ = nullptr;
    if (handle_) {
        CloseLibrary(handle_);
        handle_ = nullptr;
    }
    if (!loadedCopy_.empty()) {
        std::error_code ignored;
        fs::remove(loadedCopy_, ignored);
        loadedCopy_.clear();
    }
}

bool GameModule::HasNewBuild() const {
    if (source_.empty()) {
        return false;
    }
    std::error_code code;
    const auto time = fs::last_write_time(source_, code);
    return !code && time != sourceTime_;
}

} // namespace engine
