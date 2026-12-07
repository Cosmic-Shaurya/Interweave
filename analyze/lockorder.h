#pragma once

#include "kernel/common.h"

#include <map>

// ============================= LOCK-ORDER GRAPH =============================
// GoodLock-style prediction from event logs of runs that finished normally. Nodes are mutexes;
// when a thread takes m while holding H, every h in H gets an edge h -> m labelled with the
// thread, the full held set and the step. A successful TRYLOCK adds no edge (it cannot block) but
// counts as held afterwards; re-acquiring a cond_wait mutex counts as an acquisition. A cycle is
// a predicted deadlock: a hypothesis until a real schedule is built for it.

struct LockEdge {
    int from = 0;                   // mutex held
    int to = 0;                     // mutex taken
    int tid = 0;
    vector<int> held;               // full held set at the acquisition (sorted)
    int step = 0;
    int run = 0;                    // index of the log it came from
    bool after_rand = false;        // the thread drew iw_rand before this acquisition
};

// spawn/join lifetime of one thread in one run, as vector clocks over program order, SPAWN and JOIN
struct Lifetime {
    vector<int> start;              // clock of the SPAWN that created it (empty for thread 0)
    vector<int> end;                // clock at its EXIT (empty if it never exited)
};

struct LockGraph {
    vector<LockEdge> edges;                     // distinct (from, to, tid, held) instances
    vector<map<int, Lifetime>> lifetimes;       // per run: tid -> lifetime
    int mutexes = 0;                            // highest mutex id + 1
    int runs = 0;
};

// one predicted cycle: a sequence of edge instances e0 .. ek-1 with ei.to == e(i+1).from
struct LockCycle {
    vector<int> nodes;              // mutexes m0 -> m1 -> ... -> back to m0
    vector<LockEdge> edges;         // one witness instance per hop
};

// add the acquisitions of one event log to the graph
void addLogToGraph(LockGraph& g, const string& log_text);

// filters for cycle instances: distinct threads, no common gate lock, threads not ordered by spawn/join
struct CycleFilters {
    bool threads = true;
    bool gate = true;
    bool lifetime = false;
};

// parse "threads,gate,lifetime" or "none"
CycleFilters parseFilters(const string& spec);

// elementary cycles of length 2..4 with at least one witness passing the filters (one per node cycle)
vector<LockCycle> findCycles(const LockGraph& g, const CycleFilters& f);

// "m0->m1->m0"
string cycleName(const LockCycle& c);

// "t1:m0>m1@5" for each edge
string cycleEdges(const LockCycle& c);
