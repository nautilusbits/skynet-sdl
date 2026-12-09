#include "editor/game_process.h"

#include <string>
#include <vector>

#include "retroeng/core/log.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace skynet::editor {

#ifdef _WIN32

namespace {

std::wstring wide(const std::string& text) {
    if (text.empty()) {
        return std::wstring();
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(),
                        static_cast<int>(text.size()), out.data(), size);
    return out;
}

// One argument in a CreateProcess command line (the MSVC CRT's rules: the
// helper quotes and backslash-escapes as CommandLineToArgvW reads them).
void append_quoted(std::wstring& line, const std::wstring& arg) {
    const bool spaced = arg.empty() || arg.find_first_of(L" \t\"") !=
                                          std::wstring::npos;
    if (!spaced) {
        line += arg;
        return;
    }
    line += L'"';
    std::size_t backslashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            line.append(backslashes * 2 + 1, L'\\');
            line += L'"';
            backslashes = 0;
            continue;
        }
        line.append(backslashes, L'\\');
        backslashes = 0;
        line += c;
    }
    line.append(backslashes * 2, L'\\');
    line += L'"';
}

}  // namespace

std::unique_ptr<GameProcess> GameProcess::start(
    const std::string& exe, const std::vector<std::string>& args,
    const std::string& work_dir) {
    std::wstring line;
    append_quoted(line, wide(exe));
    for (const std::string& arg : args) {
        line += L' ';
        append_quoted(line, wide(arg));
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    std::wstring command = line;
    if (CreateProcessW(wide(exe).c_str(), command.data(), nullptr, nullptr,
                       FALSE, 0, nullptr, wide(work_dir).c_str(), &startup,
                       &info) == FALSE) {
        retroeng::Log::error(
            "Play-test",
            "the game does not start (error " + std::to_string(GetLastError()) +
                ")");
        return nullptr;
    }

    CloseHandle(info.hThread);
    std::unique_ptr<GameProcess> process(new GameProcess());
    process->process_ = info.hProcess;
    return process;
}

GameProcess::~GameProcess() { stop(); }

bool GameProcess::running() {
    if (exited_ || process_ == nullptr) {
        return false;
    }
    const DWORD state = WaitForSingleObject(static_cast<HANDLE>(process_), 0);
    if (state == WAIT_OBJECT_0) {
        CloseHandle(static_cast<HANDLE>(process_));
        process_ = nullptr;
        exited_ = true;
        return false;
    }
    return true;
}

void GameProcess::stop() {
    if (process_ == nullptr) {
        return;
    }
    HANDLE handle = static_cast<HANDLE>(process_);
    if (WaitForSingleObject(handle, 0) == WAIT_TIMEOUT) {
        TerminateProcess(handle, 0);
        WaitForSingleObject(handle, 2000);
    }
    CloseHandle(handle);
    process_ = nullptr;
    exited_ = true;
}

#else

std::unique_ptr<GameProcess> GameProcess::start(
    const std::string& exe, const std::vector<std::string>& args,
    const std::string& work_dir) {
    std::vector<std::string> argv;
    argv.push_back(exe);
    argv.insert(argv.end(), args.begin(), args.end());
    std::vector<char*> raw;
    raw.reserve(argv.size() + 1);
    for (std::string& arg : argv) {
        raw.push_back(arg.data());
    }
    raw.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) {
        retroeng::Log::error("Play-test",
                             std::string("the game does not start: ") +
                                 std::strerror(errno));
        return nullptr;
    }
    if (pid == 0) {
        if (!work_dir.empty() && chdir(work_dir.c_str()) != 0) {
            // Keep the inherited folder: the game locates its data by absolute
            // paths.
        }
        execv(exe.c_str(), raw.data());
        _exit(127);
    }

    std::unique_ptr<GameProcess> process(new GameProcess());
    process->pid_ = static_cast<int>(pid);
    return process;
}

GameProcess::~GameProcess() { stop(); }

bool GameProcess::running() {
    if (exited_ || pid_ < 0) {
        return false;
    }
    int status = 0;
    const pid_t done = waitpid(static_cast<pid_t>(pid_), &status, WNOHANG);
    if (done == pid_ || (done < 0 && errno == ECHILD)) {
        exited_ = true;
        return false;
    }
    return true;
}

void GameProcess::stop() {
    if (pid_ < 0 || exited_) {
        pid_ = -1;
        return;
    }
    if (running()) {
        kill(static_cast<pid_t>(pid_), SIGTERM);
        for (int i = 0; i < 20 && running(); ++i) {
            usleep(100000);
        }
        if (running()) {
            // Killed, then reaped: no zombie left behind.
            kill(static_cast<pid_t>(pid_), SIGKILL);
            int status = 0;
            waitpid(static_cast<pid_t>(pid_), &status, 0);
        }
    }
    pid_ = -1;
    exited_ = true;
}

#endif

}  // namespace skynet::editor
