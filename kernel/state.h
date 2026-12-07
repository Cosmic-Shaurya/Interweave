#pragma once

#include "kernel/op.h"
#include "../include/interweave.h"

#include <deque>
#include <pthread.h>

// ============================= KERNEL OBJECTS =============================

// a non-recursive mutex: LOCK is enabled only while it is free
struct MutexObj {
    int owner = -1;                 // tid holding it, -1 if free

    bool isFree() const { return owner < 0; }
};

// a counting semaphore: SEM_WAIT is enabled only while the count is positive
struct SemObj {
    int count = 0;
};

// a condition variable: a FIFO queue of sleeping waiters
struct CondObj {
    deque<int> waiters;
};

// ============================= THREADS =============================

enum ThreadState : uint8_t { TS_LIVE, TS_FINISHED };

// thread control block: kernel bookkeeping plus the host hand-off flag
struct Tcb {
    int tid = 0;
    uint8_t state = TS_LIVE;
    Op pending = {};                // the syscall this thread is stopped at
    bool blocked_logged = false;    // "blocked" already logged for the current pending op
    vector<int> held;               // mutexes held, in acquisition order
    string last_op;                 // last executed syscall ("LOCK m0 ok"), for reports
    uint64_t rng = 0;               // per-thread iw_rand state
    uint64_t local_steps = 0;       // syscalls executed by this thread (iw_time)

    iw_thread_fn spawn_fn = nullptr;   // arguments of a pending SPAWN
    void* spawn_arg = nullptr;
    iw_thread_fn fn = nullptr;         // this thread's own body
    void* arg = nullptr;

    pthread_t host_thread;
    pthread_cond_t wake_cv;         // host condvar this thread sleeps on between syscalls
    bool go = false;                // baton handed to this thread
    long result = 0;                // return value of the syscall it is stopped at
};

// ============================= KERNEL STATE =============================
// everything the detector and reports need to read; owned by the Kernel

struct KernelState {
    vector<Tcb*> threads;
    vector<MutexObj> mutexes;
    vector<SemObj> sems;
    vector<CondObj> conds;
    int step = 0;                   // number of scheduling steps executed so far

    // thread is not finished
    bool isLive(int tid) const { return threads[tid]->state == TS_LIVE; }
};

// the pending op of t can execute now (blocking is modelled as "not enabled")
bool isEnabled(const KernelState& st, const Tcb& t);
