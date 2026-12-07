#pragma once

#include "kernel/op.h"

// ============================= SCHEDULER INTERFACE =============================

// a live thread and the syscall it is stopped at
struct PendingOp {
    int tid;
    Op op;
};

// one scheduling point: every live thread's pending op, with its enabled flag
struct SchedPoint {
    int step = 0;
    vector<PendingOp> ops;          // sorted by tid
    vector<uint8_t> enabled;        // enabled[i] belongs to ops[i]
};

#define PICK_ABANDON -1             // end the run as pruned (exit 13)
#define PICK_DIVERGE -2             // the scheduler cannot follow its script (exit 11)

class Scheduler {
public:
    virtual ~Scheduler() {}

    // choose one of the enabled threads at this step, or return PICK_ABANDON / PICK_DIVERGE
    virtual int pick(int step, const vector<PendingOp>& enabled) = 0;

    // see every live thread (enabled or not) just before pick; used by the explorer link
    virtual void observe(const SchedPoint& point) { (void)point; }

    // learn what the kernel executed for the chosen thread and its result
    virtual void executed(int step, int tid, const Op& op, long result) { (void)step; (void)tid; (void)op; (void)result; }

    // the run ended with this exit code; final live threads and the finding ("finished", "deadlock <sig>")
    virtual void finished(int code, const string& finding, const SchedPoint& last) { (void)code; (void)finding; (void)last; }

    // reason for the last PICK_DIVERGE, or for a divergence detected at the end of the run
    virtual string divergence(int steps, const string& finding) { (void)steps; (void)finding; return ""; }
};

// ---------------------------- SIMPLE SCHEDULERS ----------------------------

// cycle through threads: the next enabled tid after the last one chosen
class RoundRobinScheduler : public Scheduler {
public:
    int pick(int step, const vector<PendingOp>& enabled) override;

private:
    int last = -1;
};

// uniform choice among enabled threads from a seeded generator
class RandomScheduler : public Scheduler {
public:
    explicit RandomScheduler(uint64_t seed);
    int pick(int step, const vector<PendingOp>& enabled) override;

private:
    uint64_t rng;
};

// deterministic fallback: keep running the current thread if enabled, else the lowest tid
int fallbackPick(int current, const vector<PendingOp>& enabled);

// index of tid in an enabled list, or -1
int findTid(const vector<PendingOp>& enabled, int tid);

// ---------------------------- RANDOM NUMBERS ----------------------------
// splitmix64: tiny, fully specified, identical on every machine (std distributions are not)

// advance state and return the next 64-bit value
uint64_t splitmix64(uint64_t& state);

// value in [0, bound) from state
uint32_t randBelow(uint64_t& state, uint32_t bound);
