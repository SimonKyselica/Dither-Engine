#include "program.h"

#include <cstdint>
#include <cstdlib>
#include <system_error>
#include <vector>

#include "engine/path_text.h"

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#elif defined(__APPLE__)
    #include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace {

fs::path ProgramFolder() {
#if defined(_WIN32)
    std::vector<wchar_t> path(32768);
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    return fs::path(std::wstring(path.data(), length)).parent_path();
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size); // only asks how long it is
    std::vector<char> path(size);
    _NSGetExecutablePath(path.data(), &size);
    std::error_code error;
    const fs::path program = fs::canonical(path.data(), error);
    return (error ? fs::path(path.data()) : program).parent_path();
#else
    std::error_code ignored;
    return fs::read_symlink("/proc/self/exe", ignored).parent_path();
#endif
}

} // namespace

fs::path AssetPack() {
#if defined(__APPLE__)
    return ProgramFolder().parent_path() / "Resources" / "game.data";
#else
    return ProgramFolder() / "game.data";
#endif
}

fs::path LogFile(const std::string& game) {
#if defined(_WIN32)
    const wchar_t* folder = _wgetenv(L"LOCALAPPDATA");
    return folder ? fs::path(folder) / engine::PathFromText(game) / "log.txt" : fs::path();
#else
    const char* home = std::getenv("HOME");
    return home ? fs::path(home) / "Library" / "Logs" / engine::PathFromText(game + ".log")
                : fs::path();
#endif
}
