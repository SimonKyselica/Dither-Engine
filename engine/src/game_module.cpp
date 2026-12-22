#include "engine/game_module.h"

#include <algorithm>
#include <exception>
#include <system_error>

#include "engine/path_text.h"
#include "engine/script.h"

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
    const auto isDebugBuild =
        reinterpret_cast<bool (*)()>(FindFunction(handle_, "EngineGameIsDebugBuild"));
    const auto scripts = reinterpret_cast<const std::vector<ScriptType>* (*)()>(
        FindFunction(handle_, "EngineGameScripts"));
    if (!version) {
        error = PathText(library.filename()) + " is not a game library.";
        Unload();
        return false;
    }
    // Ask for nothing else before this is certain.
    if (version() != kGameApiVersion || !isDebugBuild || !scripts) {
        error = "The game code was built for a different version of the engine. Build it again.";
        Unload();
        return false;
    }
    if (isDebugBuild() != kIsDebugBuild) {
        error = std::string("The game code is a ") + (isDebugBuild() ? "Debug" : "Release") +
                " build, but the editor is not. Build it again.";
        Unload();
        return false;
    }

    scripts_ = *scripts();
    std::sort(scripts_.begin(), scripts_.end(),
              [](const auto& a, const auto& b) { return a.name < b.name; });
    for (std::size_t i = 1; i < scripts_.size(); ++i) {
        if (scripts_[i].name == scripts_[i - 1].name) {
            error = "Two scripts are called " + scripts_[i].name + ":\n" + scripts_[i - 1].file +
                    "\n" + scripts_[i].file;
            Unload();
            return false;
        }
    }
    for (ScriptType& type : scripts_) {
        try {
            DescribeSavedFields(type);
        } catch (const std::exception& problem) {
            error = "The script " + type.name + " cannot be created: " + problem.what();
            Unload();
            return false;
        }
    }
    error.clear();
    return true;
}

const ScriptType* GameModule::FindScript(std::string_view name) const {
    const auto found = std::find_if(scripts_.begin(), scripts_.end(),
                                    [name](const auto& type) { return type.name == name; });
    return found != scripts_.end() ? &*found : nullptr;
}

void GameModule::Unload() {
    // This must go first: the functions in it are inside the library.
    scripts_.clear();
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
