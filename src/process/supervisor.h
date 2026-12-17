// process/supervisor.h - manages real local child processes: start,
// stop, poll for exit, capture stdout/stderr. This is the "Code-
// Based Mode" runtime the design notes called for - a node backed by
// an actual program instead of a purely simulated one.
//
// Deliberately PIMPL'd (Impl is only forward-declared here, defined
// in supervisor.cpp) so this header never pulls in <windows.h> or
// <unistd.h>/<sys/wait.h> - it's included from app_state.h, which is
// included by nearly everything, and windows.h in particular has
// already caused one real bug in this codebase (see
// sim::SimEngine::EnqueueMessage's comment) from leaking macros into
// unrelated code far away from the #include that caused it.

#ifndef HOMEORHESIS_PROCESS_SUPERVISOR_H
#define HOMEORHESIS_PROCESS_SUPERVISOR_H

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace homeorhesis {
namespace process {

enum class ProcessState {
    NotStarted,     // never launched, or Stop()'d and not yet restarted
    Running,
    Exited,         // process ended on its own (crash or clean exit) - see exit_code
    FailedToStart,  // the launch call itself failed (bad command, missing working dir, ...)
};

inline const char* ProcessStateLabel(ProcessState s) {
    switch (s) {
        case ProcessState::NotStarted: return "Not started";
        case ProcessState::Running: return "Running";
        case ProcessState::Exited: return "Exited";
        case ProcessState::FailedToStart: return "Failed to start";
        default: return "?";
    }
}

struct LogLine {
    std::string text;
    bool is_stderr = false;
};

// One real OS process, tracked under the node id it's backing.
class ProcessSupervisor {
public:
    ProcessSupervisor();
    ~ProcessSupervisor();
    ProcessSupervisor(const ProcessSupervisor&) = delete;
    ProcessSupervisor& operator=(const ProcessSupervisor&) = delete;

    // Launches `command` (parsed as a plain space-separated argv -
    // no shell, no quoting support yet) in `working_dir`, with `env`
    // appended to the child's inherited environment. Replaces
    // whatever was previously tracked for this node_id (stopping it
    // first if still running). Returns false (and fills `error`)
    // if the process couldn't be launched at all - a bad command is
    // a launch failure, not a `ProcessState::Exited` you'd see later.
    bool Start(int node_id, const std::string& command, const std::string& working_dir,
               const std::vector<std::pair<std::string, std::string>>& env, std::string* error);

    // Best-effort terminate. Safe to call on a node_id that isn't
    // tracked or already exited.
    void Stop(int node_id);
    void StopAll();

    // Reaps any process that exited since the last call and drains
    // newly-captured stdout/stderr into each process's log buffer -
    // call once per frame (see main.cpp's DrawFrame).
    void Update();

    bool IsTracked(int node_id) const { return processes_.find(node_id) != processes_.end(); }
    ProcessState GetState(int node_id) const;
    int GetExitCode(int node_id) const;
    const std::vector<LogLine>& GetLog(int node_id) const;

    // Public only so supervisor.cpp's free functions (in an anonymous
    // namespace, but still outside the class) can name the type -
    // its definition lives entirely in supervisor.cpp; nothing about
    // it is meant to be used outside that file.
    struct Impl;

private:
    std::unordered_map<int, std::unique_ptr<Impl>> processes_;
};

}  // namespace process
}  // namespace homeorhesis

#endif  // HOMEORHESIS_PROCESS_SUPERVISOR_H
