#pragma once

// The editor's side of Play > Play-test: a child process the editor starts and
// stops (C# System.Diagnostics.Process). Windows uses CreateProcess, elsewhere
// fork/exec; no shell is involved, so the argument list reaches the game as
// written.

#include <memory>
#include <string>
#include <vector>

namespace skynet::editor {

class GameProcess {
public:
    /// Starts `exe` with `args` (argv[0] is not repeated) in `work_dir`; null
    /// when it does not start (the reason is logged).
    static std::unique_ptr<GameProcess> start(
        const std::string& exe, const std::vector<std::string>& args,
        const std::string& work_dir);

    ~GameProcess();

    GameProcess(const GameProcess&) = delete;
    GameProcess& operator=(const GameProcess&) = delete;

    /// The process is still running (it may be polled each frame).
    bool running();

    /// Ends the process, waiting up to two seconds.
    void stop();

private:
    GameProcess() = default;

#ifdef _WIN32
    void* process_ = nullptr;  // HANDLE
#else
    int pid_ = -1;
#endif
    bool exited_ = false;
};

}  // namespace skynet::editor
