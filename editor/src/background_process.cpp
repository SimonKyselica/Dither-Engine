#include "background_process.h"

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#else
    #include <cerrno>
    #include <cstring>
    #include <fcntl.h>
    #include <poll.h>
    #include <signal.h>
    #include <spawn.h>
    #include <sys/wait.h>
    #include <unistd.h>
extern char** environ;
#endif

// What both systems share. The rest of Impl is written once for each of them.
struct Process::Impl {
    ~Impl() { Stop(); }

    bool Start(const std::vector<std::string>& command, std::string& error);
    void ReadUntilEnd(); // runs in the thread
    void Kill();

    void Stop() {
        if (thread.joinable()) {
            if (running) {
                Kill();
            }
            thread.join();
        }
    }

    void Add(const char* text, std::size_t size) {
        const std::lock_guard lock(mutex);
        for (std::size_t i = 0; i < size; ++i) {
            if (text[i] == '\n') {
                lines.push_back(std::exchange(unfinished, {}));
            } else if (text[i] != '\r') {
                unfinished += text[i];
            }
        }
    }

    void End(int code) {
        const std::lock_guard lock(mutex);
        if (!unfinished.empty()) {
            lines.push_back(std::exchange(unfinished, {}));
        }
        exitCode = code;
        running = false;
    }

    std::thread thread;
    std::atomic<bool> running = false;
    std::atomic<int> exitCode = 0;
    std::mutex mutex; // for the two below
    std::vector<std::string> lines;
    std::string unfinished;

#if defined(_WIN32)
    HANDLE process = nullptr;
    HANDLE job = nullptr; // contains the program and everything it starts
    HANDLE output = nullptr;
#else
    pid_t process = 0;
    int output = -1;
#endif
};

#if defined(_WIN32)

namespace {

std::wstring ToWide(const std::string& text) {
    const int size = static_cast<int>(text.size());
    std::wstring wide(static_cast<std::size_t>(
                          MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)),
                      L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
    return wide;
}

// Compilers often write in the old character set of the computer's language.
std::string ToUtf8(const std::string& text) {
    const int size = static_cast<int>(text.size());
    if (size == 0 ||
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0) > 0) {
        return text;
    }
    std::wstring wide(static_cast<std::size_t>(
                          MultiByteToWideChar(CP_OEMCP, 0, text.data(), size, nullptr, 0)),
                      L'\0');
    MultiByteToWideChar(CP_OEMCP, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
    const int wideSize = static_cast<int>(wide.size());
    std::string result(static_cast<std::size_t>(WideCharToMultiByte(
                           CP_UTF8, 0, wide.data(), wideSize, nullptr, 0, nullptr, nullptr)),
                       '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideSize, result.data(),
                        static_cast<int>(result.size()), nullptr, nullptr);
    return result;
}

// Windows passes all arguments as one text, and every program splits it again.
// This follows the usual rules for spaces, quotes and backslashes.
std::wstring Quoted(const std::wstring& argument) {
    if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) {
        return argument;
    }
    std::wstring result = L"\"";
    std::size_t backslashes = 0;
    for (const wchar_t letter : argument) {
        if (letter == L'\\') {
            ++backslashes;
        } else {
            result.append(letter == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
            backslashes = 0;
            result += letter;
            continue;
        }
    }
    result.append(backslashes * 2, L'\\');
    return result + L'"';
}

} // namespace

bool Process::Impl::Start(const std::vector<std::string>& command, std::string& error) {
    std::wstring line;
    for (const std::string& argument : command) {
        line += (line.empty() ? L"" : L" ") + Quoted(ToWide(argument));
    }

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE write = nullptr;
    if (!CreatePipe(&output, &write, &inherit, 0)) {
        error = "Cannot create a pipe.";
        return false;
    }
    SetHandleInformation(output, HANDLE_FLAG_INHERIT, 0);
    HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                 OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing;
    startup.hStdOutput = write;
    startup.hStdError = write;
    PROCESS_INFORMATION started{};
    const BOOL ok = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &startup,
                                   &started);
    CloseHandle(write);
    CloseHandle(nothing);
    if (!ok) {
        CloseHandle(output);
        error = "Cannot start " + command.front();
        return false;
    }
    process = started.hProcess;
    job = CreateJobObjectW(nullptr, nullptr);
    AssignProcessToJobObject(job, process);
    ResumeThread(started.hThread);
    CloseHandle(started.hThread);
    return true;
}

void Process::Impl::ReadUntilEnd() {
    char buffer[4096];
    // Helpers of the compiler can stay in memory and keep the pipe open. So the end
    // of the program counts, and not the end of the pipe.
    for (bool ended = false;;) {
        DWORD waiting = 0;
        if (!PeekNamedPipe(output, nullptr, 0, nullptr, &waiting, nullptr)) {
            waiting = 0;
        }
        if (waiting > 0) {
            DWORD size = 0;
            if (ReadFile(output, buffer, sizeof(buffer), &size, nullptr)) {
                Add(buffer, size);
            }
        } else if (ended) {
            break;
        } else {
            ended = WaitForSingleObject(process, 20) == WAIT_OBJECT_0;
        }
    }
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    CloseHandle(output);
    CloseHandle(process);
    CloseHandle(job);
    End(static_cast<int>(code));
}

void Process::Impl::Kill() {
    TerminateJobObject(job, 1);
}

#else

namespace {

std::string ToUtf8(const std::string& text) {
    return text; // it already is
}

} // namespace

bool Process::Impl::Start(const std::vector<std::string>& command, std::string& error) {
    int ends[2];
    if (pipe(ends) != 0) {
        error = "Cannot create a pipe.";
        return false;
    }
    output = ends[0];
    // Other programs that we start must not get this pipe too.
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&files, ends[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&files, ends[1], STDERR_FILENO);
    // A group of its own, so that Kill reaches everything it starts.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);

    std::vector<char*> arguments;
    for (const std::string& argument : command) {
        arguments.push_back(const_cast<char*>(argument.c_str()));
    }
    arguments.push_back(nullptr);
    const int problem = posix_spawnp(&process, arguments[0], &files, &attributes, arguments.data(),
                                     environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&files);
    close(ends[1]);
    if (problem != 0) {
        close(output);
        error = "Cannot start " + command.front() + ": " + std::strerror(problem);
        return false;
    }
    return true;
}

void Process::Impl::ReadUntilEnd() {
    char buffer[4096];
    int status = 0;
    // The end of the program counts, and not the end of the pipe, which something
    // that keeps running could hold open.
    for (bool ended = false;;) {
        pollfd waiting{.fd = output, .events = POLLIN, .revents = 0};
        const bool any = poll(&waiting, 1, ended ? 0 : 20) > 0;
        const ssize_t size = any ? read(output, buffer, sizeof(buffer)) : 0;
        if (size > 0) {
            Add(buffer, static_cast<std::size_t>(size));
        } else if (ended) {
            break;
        } else {
            // With the pipe closed, there is nothing left to do but wait.
            ended = waitpid(process, &status, any ? 0 : WNOHANG) == process;
        }
    }
    close(output);
    End(WIFEXITED(status) ? WEXITSTATUS(status) : 1);
}

void Process::Impl::Kill() {
    kill(-process, SIGTERM);
}

#endif

Process::Process() = default;
Process::~Process() = default;

bool Process::Start(const std::vector<std::string>& command, std::string& error) {
    impl_ = std::make_unique<Impl>();
    if (!impl_->Start(command, error)) {
        impl_.reset();
        return false;
    }
    impl_->running = true;
    impl_->thread = std::thread([impl = impl_.get()] { impl->ReadUntilEnd(); });
    return true;
}

std::vector<std::string> Process::TakeLines() {
    if (!impl_) {
        return {};
    }
    std::vector<std::string> lines;
    {
        const std::lock_guard lock(impl_->mutex);
        lines.swap(impl_->lines);
    }
    for (std::string& line : lines) {
        line = ToUtf8(line);
    }
    return lines;
}

bool Process::IsRunning() const {
    return impl_ && impl_->running;
}

int Process::ExitCode() const {
    return impl_ ? impl_->exitCode.load() : 1;
}

void Process::Stop() {
    impl_.reset();
}
