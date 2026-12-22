#pragma once

// Not called process.h, because Windows has a system file with that name.

#include <memory>
#include <string>
#include <vector>

// Runs another program in the background, such as CMake, and collects what it
// prints. All text is UTF-8.
class Process {
public:
    Process();
    ~Process(); // stops the program
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // The first text is the program and the others are its arguments. Returns
    // false and explains why if it cannot start.
    bool Start(const std::vector<std::string>& command, std::string& error);

    // Everything printed since the last call, one text per line.
    std::vector<std::string> TakeLines();

    bool IsRunning() const;
    int ExitCode() const; // once it has ended; 0 usually means success

    // Ends the program together with everything it started.
    void Stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
