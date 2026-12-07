#pragma once

#include "analyze/lockorder.h"

// ============================= FIX SUGGESTION =============================
// a global lock order from the lock-order graph: Kahn's topological sort if the graph is acyclic;
// otherwise the smallest set of (held -> wanted) edges whose removal makes it acyclic (subsets are
// tried in increasing size, fewest acquisitions first), reported as the acquisitions to change.

struct FixSuggestion {
    bool acyclic = true;            // the graph had no cycle at all
    bool found = false;             // an order was found (always, unless more than 3 edges must go)
    vector<int> order;              // mutexes, first to last
    vector<LockEdge> removed;       // one witness per removed edge (thread, held, wanted, step)
    bool data_dependent = false;    // a removed acquisition follows an iw_rand draw in its thread
    vector<string> lines;           // the suggestions, most preferred first, including the concrete edit
};

// compute the order and the suggested edits
FixSuggestion suggestFix(const LockGraph& g);
