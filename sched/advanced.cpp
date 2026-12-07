#include "sched/advanced.h"

#include <algorithm>
#include <cstdlib>

// ============================= PCT =============================

// draw depth-1 distinct change points in [1, steps]
PctScheduler::PctScheduler(uint64_t seed, int d, int steps) : rng(seed ^ 0x5DEECE66Dull), depth(d) {
    if (steps < 1) steps = 1;
    while ((int)change_steps.size() < depth - 1 && (int)change_steps.size() < steps) {
        int s = 1 + randBelow(rng, steps);
        if (find(change_steps.begin(), change_steps.end(), s) == change_steps.end()) change_steps.push_back(s);
    }
    sort(change_steps.begin(), change_steps.end());
}

// priority of tid, drawn at random (always >= depth) the first time the thread is seen
uint64_t PctScheduler::priorityOf(int tid) {
    auto it = prio.find(tid);
    if (it != prio.end()) return it->second;
    uint64_t p = depth + (splitmix64(rng) >> 8);
    prio[tid] = p;
    return p;
}

// highest-priority enabled thread
int PctScheduler::highest(const vector<PendingOp>& enabled) {
    int best = -1;
    uint64_t best_p = 0;
    for (const PendingOp& p : enabled) {
        uint64_t pr = priorityOf(p.tid);
        if (best < 0 || pr > best_p) {
            best = p.tid;
            best_p = pr;
        }
    }
    return best;
}

// highest-priority enabled thread; at the i-th change point that thread drops to priority i+1,
// below every initial priority (as in the PCT paper)
int PctScheduler::pick(int step, const vector<PendingOp>& enabled) {
    int best = highest(enabled);
    for (size_t i = 0; i < change_steps.size(); i++) {
        if (change_steps[i] != step) continue;
        prio[best] = i + 1;
        best = highest(enabled);
    }
    return best;
}

// ============================= BOUNDED PREEMPTIONS =============================

// seed the random choices and set the preemption budget
BoundedScheduler::BoundedScheduler(uint64_t seed, int max_preemptions) : rng(seed), budget(max_preemptions) {}

// random choice, but keep the current thread once the budget is used up
int BoundedScheduler::pick(int step, const vector<PendingOp>& enabled) {
    (void)step;
    bool current_enabled = findTid(enabled, current) >= 0;
    int c;
    if (current_enabled && used >= budget) c = current;
    else c = enabled[randBelow(rng, enabled.size())].tid;
    if (current_enabled && c != current) used++;
    current = c;
    return c;
}

// ============================= DIRECTED =============================

// parse "1:0>1,2:1>0" (tid:held>wanted, comma-separated) into cycle edges; false if malformed
bool parseCycleSpec(const string& spec, vector<CycleEdge>& out) {
    out.clear();
    string item;
    for (char ch : spec + ",") {
        if (ch != ',') {
            item += ch;
            continue;
        }
        if (item.empty()) continue;
        CycleEdge e;
        if (sscanf(item.c_str(), "%d:%d>%d", &e.tid, &e.held, &e.wanted) != 3) return false;
        out.push_back(e);
        item.clear();
    }
    return out.size() >= 2;
}

// keep the cycle; the fallback among unpaused threads is seeded random
DirectedScheduler::DirectedScheduler(uint64_t seed, const vector<CycleEdge>& cycle) : rng(seed), edges(cycle) {}

// p is a cycle thread holding its first lock and about to take its second
bool DirectedScheduler::atCriticalPoint(const PendingOp& p) const {
    if (p.op.kind != OP_LOCK) return false;
    auto it = held.find(p.tid);
    if (it == held.end()) return false;
    for (const CycleEdge& e : edges) {
        if (e.tid != p.tid || e.wanted != p.op.obj) continue;
        if (find(it->second.begin(), it->second.end(), e.held) != it->second.end()) return true;
    }
    return false;
}

// run an unpaused thread (current one if possible); if only paused threads can run, release one
int DirectedScheduler::pick(int step, const vector<PendingOp>& enabled) {
    (void)step;
    vector<int> free_tids;
    for (const PendingOp& p : enabled) {
        if (!atCriticalPoint(p)) free_tids.push_back(p.tid);
    }
    if (free_tids.empty()) {
        current = enabled[randBelow(rng, enabled.size())].tid;
        return current;
    }
    if (find(free_tids.begin(), free_tids.end(), current) == free_tids.end()) {
        current = free_tids[randBelow(rng, free_tids.size())];
    }
    return current;
}

// track which mutexes every thread holds
void DirectedScheduler::executed(int step, int tid, const Op& op, long result) {
    (void)step;
    vector<int>& h = held[tid];
    if (op.kind == OP_LOCK || (op.kind == OP_TRYLOCK && result == 1)) h.push_back(op.obj);
    if (op.kind == OP_UNLOCK) h.erase(remove(h.begin(), h.end(), op.obj), h.end());
    if (op.kind == OP_COND_WAIT) h.erase(remove(h.begin(), h.end(), op.obj2), h.end());
}

// ============================= FACTORY =============================

// build pct, bounded or directed schedulers from options; nullptr with err if the name is unknown
Scheduler* makeAdvancedScheduler(const Options& opts, uint64_t seed, string& err) {
    if (opts.sched == "pct") {
        int steps = opts.pct_steps > 0 ? opts.pct_steps : 100;
        return new PctScheduler(seed, opts.pct_depth, steps);
    }
    if (opts.sched == "bounded") return new BoundedScheduler(seed, opts.max_preemptions);
    if (opts.sched == "directed") {
        vector<CycleEdge> cycle;
        if (!parseCycleSpec(opts.cycle_spec, cycle)) {
            err = "--sched directed needs --cycle tid:held>wanted,... (at least two edges)";
            return nullptr;
        }
        return new DirectedScheduler(seed, cycle);
    }
    err = "unknown scheduler '" + opts.sched + "'";
    return nullptr;
}
