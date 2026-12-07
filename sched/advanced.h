#pragma once

#include "sched/scheduler.h"
#include "launcher/options.h"

#include <map>

// ============================= ADVANCED SCHEDULERS =============================

// PCT (Burckhardt et al., ASPLOS 2010): every thread gets a random priority (at least depth), the
// highest-priority enabled thread always runs, and at depth-1 random steps in [1, steps] the
// running thread's priority drops below all initial ones. A bug of depth d is hit with probability
// at least 1 / (n * k^(d-1)) per run for n threads and k steps.
class PctScheduler : public Scheduler {
public:
    PctScheduler(uint64_t seed, int depth, int steps);
    int pick(int step, const vector<PendingOp>& enabled) override;

private:
    uint64_t rng;
    int depth;
    vector<int> change_steps;       // sorted step numbers where a priority drops
    map<int, uint64_t> prio;        // tid -> priority (higher runs first)

    uint64_t priorityOf(int tid);
    int highest(const vector<PendingOp>& enabled);
};

// random scheduling that never preempts more than max_preemptions times: once the budget is used,
// the running thread keeps running while it is enabled. A switch because the thread blocked or
// finished is free. If bounded exploration covered every schedule with at most k preemptions,
// every run of this scheduler with the same k is one of them.
class BoundedScheduler : public Scheduler {
public:
    BoundedScheduler(uint64_t seed, int max_preemptions);
    int pick(int step, const vector<PendingOp>& enabled) override;

private:
    uint64_t rng;
    int budget;
    int used = 0;
    int current = -1;
};

// one edge of a predicted lock-order cycle: thread tid holds `held` and then takes `wanted`
struct CycleEdge {
    int tid;
    int held;
    int wanted;
};

// directed scheduler for a predicted cycle: runs a random fallback, but pauses a cycle thread when
// it holds its first lock and is about to take its second, so the other cycle threads can reach
// their own first locks. If every cycle thread is paused this way, they deadlock.
class DirectedScheduler : public Scheduler {
public:
    DirectedScheduler(uint64_t seed, const vector<CycleEdge>& cycle);
    int pick(int step, const vector<PendingOp>& enabled) override;
    void executed(int step, int tid, const Op& op, long result) override;

private:
    uint64_t rng;
    vector<CycleEdge> edges;
    map<int, vector<int>> held;     // tid -> mutexes held (tracked from executed ops)
    int current = -1;

    bool atCriticalPoint(const PendingOp& p) const;
};

// parse "1:0>1,2:1>0" (tid:held>wanted, comma-separated) into cycle edges; false if malformed
bool parseCycleSpec(const string& spec, vector<CycleEdge>& out);

// build pct, bounded or directed schedulers from options; nullptr with err if the name is unknown
Scheduler* makeAdvancedScheduler(const Options& opts, uint64_t seed, string& err);
