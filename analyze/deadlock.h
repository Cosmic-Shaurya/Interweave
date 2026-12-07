#pragma once

#include "kernel/state.h"

// ============================= DEADLOCK DETECTION =============================
// wait-for graph: nodes are threads; A -> B when A waits for a mutex B holds or joins B. Each thread
// waits on at most one thing, so a cycle is found by following single pointers.

// one unfinished thread in a deadlock report
struct StuckThread {
    int tid = 0;
    vector<int> held;               // mutexes held
    string waits;                   // object waited on: "m1", "c0", "s2", "t3"
    string wait_desc;               // e.g. "LOCK m1 (owner t2)"
    string last_op;                 // last executed syscall
    bool in_cycle = false;
};

struct DeadlockInfo {
    string kind;                    // lock_cycle | lost_signal | semaphore_deadlock | stuck_other
    string subtype;                 // nested_monitor for a lost_signal whose waiter holds a needed lock
    vector<StuckThread> threads;    // every unfinished thread, by tid
    vector<int> cycle;              // threads of one wait-for cycle, if any
    string signature;               // kind plus sorted (tid, waited, held) list
};

// thread that t waits for in the wait-for graph (lock owner or join target), or -1
int waitTarget(const KernelState& st, const Tcb& t);

// threads on a wait-for cycle reachable from tid (empty if none); a self-relock is a cycle of one
vector<int> cycleFrom(const KernelState& st, int tid);

// classify the state where no thread is enabled but some are unfinished
DeadlockInfo analyzeDeadlock(const KernelState& st);

// object a blocked thread waits on, as "m1", "c0", "s2" or "t3"; "-" if not blocked
string waitedObject(const Tcb& t);

// human-readable report; the schedule path and replay command are added when given
string formatReport(const DeadlockInfo& d, int step, int cycle_step, const string& schedule_path,
                    const string& replay_cmd);
