#pragma once

#include "kernel/event_log.h"
#include "kernel/state.h"
#include "sched/scheduler.h"

// ============================= KERNEL =============================
// runs a program one thread at a time. Every program thread is a host thread parked on its own
// condvar; at a syscall it records its pending op, hands the baton to the kernel loop and waits.
// The loop sees every live thread stopped, asks the scheduler for one enabled thread, executes that
// thread's op, logs it and hands the baton back to that thread alone.

struct KernelConfig {
    string program;                 // program name for schedule files and reports
    string prog_arg;                // fixed argument returned by iw_arg()
    uint64_t rand_seed = 0;         // seeds the per-thread iw_rand generators
    bool record = true;             // build log, trace and schedule (explorer children turn it off)
    bool quiet = false;             // do not print the deadlock report to stdout
    string log_path;                // event log output ("" = none)
    string trace_path;              // scheduling trace output
    string report_path;             // deadlock report output
    string save_path;               // schedule file output ("" = only on deadlock, to a default name)
    string replay_prefix;           // replay command up to the schedule path, for the report
    string replay_suffix;           // rest of the replay command after the schedule path
    string lockdep_order;           // comma-separated mutex order to check acquisitions against
};

class Kernel {
public:
    Kernel(Scheduler* scheduler, const KernelConfig& config);

    // start thread 0 running fn(arg) on a new host thread and run the scheduling loop on this one
    [[noreturn]] void runMain(iw_thread_fn fn, void* arg);

    // shim mode: make the calling host thread thread 0 and run the loop on a new host thread
    void adoptCallerAsMain();

    // called by a program thread: stop at op, wait for the kernel to execute it, return its result
    long syscall(const Op& op, iw_thread_fn fn = nullptr, void* arg = nullptr);

    // called by a program thread holding the baton: end the execution with code and message
    [[noreturn]] void failFromThread(int code, const string& msg);

    // shim mode: thread 0 is leaving the process (main returned); treat as the end of the run
    [[noreturn]] void finishFromMainExit();

    const KernelConfig& config() const { return cfg; }

    // the calling host thread is a program thread of this kernel
    bool onProgramThread() const;

    // tid of the calling program thread (-1 if it is not one)
    int currentTid() const;

private:
    friend struct KernelLoopAccess;

    Scheduler* sched;
    KernelConfig cfg;
    KernelState st;

    pthread_mutex_t mu;             // guards the hand-off flags below and all kernel state
    pthread_cond_t kernel_cv;       // kernel loop sleeps here between steps
    bool kernel_turn = false;       // a program thread has stopped and handed the baton back

    EventLog log;
    string trace;
    vector<int> choices;            // chosen tid per step
    vector<string> chosen_ops;      // pending op of the chosen thread per step
    int cycle_step = -1;            // step at which a wait-for cycle first formed
    vector<int> lockdep_rank;       // rank per mutex id for the lockdep check, -1 if unranked
    string lockdep_report;

    // ---------------------------- HAND-OFF ----------------------------
    Tcb* newThread(iw_thread_fn fn, void* arg);
    void launchThread(Tcb* t);
    void waitTurn();
    void wake(Tcb* t, long result);

    // ---------------------------- SCHEDULING ----------------------------
    [[noreturn]] void loop();
    SchedPoint buildPoint();
    bool execute(Tcb* t, long& result, string& result_text);
    void fillCreationIds(Op& op) const;

    // ---------------------------- CHECKS ----------------------------
    void checkMutex(int m, const char* what);
    void checkLockdep(Tcb* t, int m);
    [[noreturn]] void programError(const string& msg);

    // ---------------------------- ENDING A RUN ----------------------------
    [[noreturn]] void finishRun(int code, const string& finding, const SchedPoint& last,
                                const string& message);
    [[noreturn]] void finishDeadlock(const SchedPoint& last);
    string savedSchedulePath(int code);
    void writeOutputs(int code, const string& finding, const string& sched_path);
};

extern Kernel* g_kernel;
