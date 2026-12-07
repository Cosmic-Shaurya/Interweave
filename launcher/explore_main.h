#pragma once

#include "explore/explorer.h"
#include "explore/summary.h"
#include "launcher/options.h"

#include <set>

// ============================= EXPLORATION DRIVER =============================

// explorer settings for one search over the program named by opts
ExploreConfig exploreConfigFrom(const Options& opts, const string& mode, int bound);

// run a whole search, forking one child per execution; the parent stays single-threaded
ExploreStats exploreWithForks(const Options& opts, const ExploreConfig& ec);

// sorted findings ("deadlock <signature>", "check_failed ...") of a search
set<string> findingSet(const ExploreStats& s);


// --fuzz N: random small programs, brute force against DPOR (launcher/fuzz_main.cpp)
int fuzzMain(const Options& opts);

// --iterate-bounds: bounded exploration with bound 0, 1, ... (launcher/bounds_main.cpp)
int boundsMain(const Options& opts);
