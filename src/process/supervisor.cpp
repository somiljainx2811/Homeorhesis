// process/supervisor.cpp - see supervisor.h for the public API and
// why this is PIMPL'd. Each platform's spawn/poll/terminate/read
// code is isolated in its own #if defined(_WIN32) block so neither
// platform's syscalls are visible to (or need to compile on) the
// other.

#include "process/supervisor.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <sstream>
#include <thread>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace homeorhesis {
namespace process {

namespace {

constexpr size_t kMaxLogLines = 500;

// No shell, no quoting - a plain space-separated argv. Good enough
// for launching "python worker.py" or "node server.js"; a command
// that needs actual shell parsing (pipes, quoted args with spaces)
// isn't supported yet.
std::vector<std::string> SplitCommand(const std::string& command) {
    std::vector<std::string> parts;
    std::istringstream iss(command);
    std::string tok;
    while (iss >> tok) parts.push_back(tok);
    return parts;
}

}  // namespace

struct ProcessSupervisor::Impl {
    ProcessState state = ProcessState::NotStarted;
    int exit_code = 0;
    std::vector<LogLine> log;

    // The reader threads (one per pipe) only ever push onto
    // pending_lines; Update(), on the main thread, is the only thing
    // that drains it into `log` - keeps the mutex's critical section
    // trivial and keeps `log` itself single-threaded (safe to read
    // from GetLog() with no lock, since it's only ever touched from
    // the main thread's Update()/GetLog() calls).
    std::mutex pending_mutex;
    std::vector<LogLine> pending_lines;
    std::atomic<bool> reader_running{false};
    std::thread stdout_thread, stderr_thread;

#if defined(_WIN32)
    PROCESS_INFORMATION pi{};
    HANDLE stdout_read = nullptr;
    HANDLE stderr_read = nullptr;
#else
    pid_t pid = -1;
    int stdout_fd = -1;
    int stderr_fd = -1;
#endif

    ~Impl() { Cleanup(); }

    void PushLine(std::string text, bool is_stderr) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_lines.push_back(LogLine{std::move(text), is_stderr});
    }

    void DrainPending() {
        std::vector<LogLine> drained;
        {
            std::lock_guard<std::mutex> lock(pending_mutex);
            if (pending_lines.empty()) return;
            drained.swap(pending_lines);
        }
        for (LogLine& l : drained) log.push_back(std::move(l));
        if (log.size() > kMaxLogLines) log.erase(log.begin(), log.begin() + static_cast<long>(log.size() - kMaxLogLines));
    }

    void JoinReaderThreads() {
        reader_running = false;
        if (stdout_thread.joinable()) stdout_thread.join();
        if (stderr_thread.joinable()) stderr_thread.join();
    }

#if defined(_WIN32)
    void Cleanup() {
        JoinReaderThreads();
        if (pi.hProcess) { CloseHandle(pi.hProcess); pi.hProcess = nullptr; }
        if (pi.hThread) { CloseHandle(pi.hThread); pi.hThread = nullptr; }
        if (stdout_read) { CloseHandle(stdout_read); stdout_read = nullptr; }
        if (stderr_read) { CloseHandle(stderr_read); stderr_read = nullptr; }
    }
#else
    void Cleanup() {
        JoinReaderThreads();
        if (stdout_fd >= 0) { close(stdout_fd); stdout_fd = -1; }
        if (stderr_fd >= 0) { close(stderr_fd); stderr_fd = -1; }
    }
#endif
};

namespace {

#if defined(_WIN32)

// Blocking-read loop on a background thread: ReadFile returns FALSE
// (or 0 bytes) once the child exits and closes its end of the pipe,
// which is this loop's only exit condition besides reader_running
// being cleared from JoinReaderThreads().
void ReaderThreadWin32(ProcessSupervisor::Impl* impl, HANDLE handle, bool is_stderr) {
    std::string partial;
    char buf[4096];
    while (impl->reader_running.load()) {
        DWORD bytes_read = 0;
        BOOL ok = ReadFile(handle, buf, sizeof(buf), &bytes_read, nullptr);
        if (!ok || bytes_read == 0) break;
        partial.append(buf, bytes_read);
        size_t nl;
        while ((nl = partial.find('\n')) != std::string::npos) {
            std::string line = partial.substr(0, nl);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            impl->PushLine(std::move(line), is_stderr);
            partial.erase(0, nl + 1);
        }
    }
    if (!partial.empty()) impl->PushLine(std::move(partial), is_stderr);
}

bool StartImpl(ProcessSupervisor::Impl* impl, const std::vector<std::string>& argv, const std::string& working_dir,
               const std::vector<std::pair<std::string, std::string>>& env, std::string* error) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE stdout_write = nullptr, stderr_write = nullptr;
    if (!CreatePipe(&impl->stdout_read, &stdout_write, &sa, 0) ||
        !CreatePipe(&impl->stderr_read, &stderr_write, &sa, 0)) {
        if (error) *error = "CreatePipe failed";
        return false;
    }
    // The ends this process reads from must NOT be inherited by the
    // child, or the child holding its own read end open would keep
    // the pipe alive forever after exit (ReadFile would never see
    // EOF) - the standard MSDN redirected-I/O gotcha.
    SetHandleInformation(impl->stdout_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(impl->stderr_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = stdout_write;
    si.hStdError = stderr_write;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    std::string cmdline;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i) cmdline += ' ';
        cmdline += argv[i];
    }
    std::vector<char> cmdline_buf(cmdline.begin(), cmdline.end());
    cmdline_buf.push_back('\0');

    // Simplest correct way to inject extra env vars without hand-
    // building a full environment block: temporarily set them on
    // THIS process (Start() only ever runs on the main thread, so
    // there's no concurrent-launch race), pass lpEnvironment=nullptr
    // so the child inherits everything (including these), then
    // unset them again right after CreateProcess returns.
    for (const auto& kv : env) SetEnvironmentVariableA(kv.first.c_str(), kv.second.c_str());

    BOOL ok = CreateProcessA(nullptr, cmdline_buf.data(), nullptr, nullptr, TRUE, 0, nullptr,
                              working_dir.empty() ? nullptr : working_dir.c_str(), &si, &impl->pi);

    for (const auto& kv : env) SetEnvironmentVariableA(kv.first.c_str(), nullptr);

    CloseHandle(stdout_write);
    CloseHandle(stderr_write);

    if (!ok) {
        if (error) *error = "CreateProcess failed (error " + std::to_string(GetLastError()) + ")";
        CloseHandle(impl->stdout_read); impl->stdout_read = nullptr;
        CloseHandle(impl->stderr_read); impl->stderr_read = nullptr;
        return false;
    }
    return true;
}

void PollExitImpl(ProcessSupervisor::Impl* impl) {
    if (impl->state != ProcessState::Running) return;
    if (WaitForSingleObject(impl->pi.hProcess, 0) != WAIT_OBJECT_0) return;
    DWORD code = 0;
    GetExitCodeProcess(impl->pi.hProcess, &code);
    impl->exit_code = static_cast<int>(code);
    impl->state = ProcessState::Exited;
    impl->JoinReaderThreads();
}

void StopImpl(ProcessSupervisor::Impl* impl) {
    if (impl->state == ProcessState::Running && impl->pi.hProcess) {
        TerminateProcess(impl->pi.hProcess, 1);
        WaitForSingleObject(impl->pi.hProcess, 2000);
    }
    impl->JoinReaderThreads();
    impl->state = ProcessState::NotStarted;
}

#else  // POSIX

void ReaderThreadPosix(ProcessSupervisor::Impl* impl, int fd, bool is_stderr) {
    std::string partial;
    char buf[4096];
    while (impl->reader_running.load()) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            partial.append(buf, static_cast<size_t>(n));
            size_t nl;
            while ((nl = partial.find('\n')) != std::string::npos) {
                impl->PushLine(partial.substr(0, nl), is_stderr);
                partial.erase(0, nl + 1);
            }
        } else if (n == 0) {
            break;  // EOF - child closed its end (exited)
        } else if (errno != EINTR) {
            break;
        }
    }
    if (!partial.empty()) impl->PushLine(std::move(partial), is_stderr);
}

bool StartImpl(ProcessSupervisor::Impl* impl, const std::vector<std::string>& argv, const std::string& working_dir,
               const std::vector<std::pair<std::string, std::string>>& env, std::string* error) {
    int out_pipe[2], err_pipe[2];
    if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
        if (error) *error = "pipe() failed";
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        if (error) *error = "fork() failed";
        return false;
    }

    if (pid == 0) {
        // Child: wire stdout/stderr to the pipes' write ends, set the
        // requested env vars (setenv before execvp is simpler than
        // building an explicit envp array), cd into working_dir, and
        // exec - execvp does the PATH search for us, matching the
        // "python worker.py" / "node server.js" style commands this
        // is meant for.
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);
        if (!working_dir.empty()) {
            if (chdir(working_dir.c_str()) != 0) _exit(127);
        }
        for (const auto& kv : env) setenv(kv.first.c_str(), kv.second.c_str(), 1);

        std::vector<char*> c_argv;
        c_argv.reserve(argv.size() + 1);
        for (const std::string& a : argv) c_argv.push_back(const_cast<char*>(a.c_str()));
        c_argv.push_back(nullptr);
        execvp(c_argv[0], c_argv.data());
        _exit(127);  // execvp only returns on failure
    }

    // Parent.
    close(out_pipe[1]);
    close(err_pipe[1]);
    impl->pid = pid;
    impl->stdout_fd = out_pipe[0];
    impl->stderr_fd = err_pipe[0];
    return true;
}

void PollExitImpl(ProcessSupervisor::Impl* impl) {
    if (impl->state != ProcessState::Running) return;
    int status = 0;
    pid_t r = waitpid(impl->pid, &status, WNOHANG);
    if (r == 0 || r < 0) return;  // still running (0) or no such child yet/error (< 0)
    impl->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    impl->state = ProcessState::Exited;
    impl->JoinReaderThreads();
}

void StopImpl(ProcessSupervisor::Impl* impl) {
    if (impl->state == ProcessState::Running && impl->pid > 0) {
        // SIGKILL rather than SIGTERM: this is a "Stop Process" button
        // on a simulator, not a production supervisor - a guaranteed,
        // immediate stop this frame matters more than giving the
        // child a chance to clean up.
        kill(impl->pid, SIGKILL);
        int status = 0;
        waitpid(impl->pid, &status, 0);
    }
    impl->JoinReaderThreads();
    impl->state = ProcessState::NotStarted;
}

#endif

}  // namespace

ProcessSupervisor::ProcessSupervisor() = default;

ProcessSupervisor::~ProcessSupervisor() { StopAll(); }

bool ProcessSupervisor::Start(int node_id, const std::string& command, const std::string& working_dir,
                               const std::vector<std::pair<std::string, std::string>>& env, std::string* error) {
    std::vector<std::string> argv = SplitCommand(command);
    if (argv.empty()) {
        if (error) *error = "empty command";
        return false;
    }

    Stop(node_id);  // replace whatever was there, if anything

    auto impl = std::make_unique<Impl>();
    impl->reader_running = true;
    bool ok = StartImpl(impl.get(), argv, working_dir, env, error);
    if (!ok) {
        impl->state = ProcessState::FailedToStart;
        impl->reader_running = false;
        processes_[node_id] = std::move(impl);
        return false;
    }
    impl->state = ProcessState::Running;

#if defined(_WIN32)
    Impl* raw = impl.get();
    impl->stdout_thread = std::thread(ReaderThreadWin32, raw, raw->stdout_read, false);
    impl->stderr_thread = std::thread(ReaderThreadWin32, raw, raw->stderr_read, true);
#else
    Impl* raw = impl.get();
    impl->stdout_thread = std::thread(ReaderThreadPosix, raw, raw->stdout_fd, false);
    impl->stderr_thread = std::thread(ReaderThreadPosix, raw, raw->stderr_fd, true);
#endif

    processes_[node_id] = std::move(impl);
    return true;
}

void ProcessSupervisor::Stop(int node_id) {
    auto it = processes_.find(node_id);
    if (it == processes_.end()) return;
    StopImpl(it->second.get());
}

void ProcessSupervisor::StopAll() {
    for (auto& kv : processes_) StopImpl(kv.second.get());
}

void ProcessSupervisor::Update() {
    for (auto& kv : processes_) {
        kv.second->DrainPending();
        PollExitImpl(kv.second.get());
    }
}

ProcessState ProcessSupervisor::GetState(int node_id) const {
    auto it = processes_.find(node_id);
    return it != processes_.end() ? it->second->state : ProcessState::NotStarted;
}

int ProcessSupervisor::GetExitCode(int node_id) const {
    auto it = processes_.find(node_id);
    return it != processes_.end() ? it->second->exit_code : 0;
}

const std::vector<LogLine>& ProcessSupervisor::GetLog(int node_id) const {
    static const std::vector<LogLine> kEmpty;
    auto it = processes_.find(node_id);
    return it != processes_.end() ? it->second->log : kEmpty;
}

}  // namespace process
}  // namespace homeorhesis
