#pragma once

#include "kernel/common.h"

// ============================= OPERATIONS =============================
// a syscall as the kernel and the explorer see it: what a thread is about to do (pending) or did

enum OpKind : uint8_t {
    OP_SPAWN, OP_JOIN, OP_LOCK, OP_TRYLOCK, OP_UNLOCK,
    OP_MUTEX_INIT, OP_SEM_INIT, OP_SEM_WAIT, OP_SEM_POST,
    OP_COND_INIT, OP_COND_WAIT, OP_COND_SIGNAL, OP_COND_BROADCAST,
    OP_YIELD, OP_RAND, OP_TIME, OP_EXIT,
    OP_KIND_COUNT
};

enum OpPhase : uint8_t {
    PHASE_NONE,          // an ordinary call
    PHASE_COND_SLEEP,    // COND_WAIT after releasing its mutex, waiting for a signal (never enabled)
    PHASE_RELOCK         // LOCK issued by the kernel to re-acquire a cond_wait mutex after a signal
};

// plain data so it can be copied through the explorer's pipe
struct Op {
    uint8_t kind;
    uint8_t phase;
    int32_t obj;      // mutex, semaphore, condvar or thread id; for SPAWN/*_INIT the id it will create; -1 if none
    int32_t obj2;     // mutex of a COND_WAIT, -1 otherwise
    int32_t arg;      // RAND bound or SEM_INIT count
};

// an op with no objects
Op makeOp(uint8_t kind, int32_t obj = -1, int32_t obj2 = -1, int32_t arg = 0);

// name used in logs and schedule files, e.g. "LOCK"
const char* opName(uint8_t kind);

// object column of a log line, e.g. "m1", "c0,m2", "t3" or "-"
string opObject(const Op& op);

// "tid:OP:obj" as used in traces and schedule files
string opString(int tid, const Op& op);

// two ops are the same pending operation (kind, phase and objects)
bool sameOp(const Op& a, const Op& b);
