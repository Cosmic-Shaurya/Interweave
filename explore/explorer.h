#pragma once

#include "explore/link.h"

#include <map>

// ============================= STATELESS EXPLORER =============================
// depth-first search over schedules without storing program state: every execution is a fresh
// forked child that replays a prefix of choices and then continues with the fallback policy.
// One frame per step records the state's pending ops, the thread chosen, the threads already
// tried (done), the threads still to try (backtrack) and the sleep set. The next execution
// branches at the deepest frame with an untried candidate.
//
// The explorer never forks itself: a driver asks nextExecution() for a prefix, forks a child that
// runs the program with a RemoteScheduler, and hands the pipes to runExecution(). This lets the
// same explorer run inside the launcher and inside the LD_PRELOAD shim's constructor.

struct ExploreConfig {
    string mode = "dpor";           // brute | sleep | dpor | dpor+sleep
    long max_execs = 2000000;
    double timeout_s = 600;
    int bound = -1;                 // preemption bound, -1 = unbounded
    bool stop_first = false;        // stop after the first deadlock
    string program;                 // for schedule files
    string prog_arg;
    uint64_t rand_seed = 0;
    string out_dir = ".";           // where schedules of new findings go ("" = do not save)
};

// one distinct outcome (deadlock signature or failed check) and how it was found
struct Finding {
    long runs = 0;                  // executions that ended with it
    long first_exec = 0;            // 1-based execution number that found it first
    int preemptions = 0;            // preemptions in that first schedule
    string schedule_path;
};

struct ExploreStats {
    long executions = 0;            // child runs, including pruned ones
    long finished_runs = 0;
    long deadlock_runs = 0;
    long check_runs = 0;
    long pruned_runs = 0;           // every enabled thread asleep (exit 13)
    long bound_pruned = 0;          // runs abandoned because any continuation exceeds the bound
    long max_depth = 0;
    long sleep_anomalies = 0;       // sleeping thread found disabled (would indicate a wrong independence rule)
    bool complete = false;          // the whole search space (within the bound) was covered
    string stop_reason;             // cap | timeout | first | error, when not complete
    string error;
    double seconds = 0;
    map<string, Finding> findings;  // "deadlock <signature>" or "check_failed <msg>"
};

// one step of the current execution
struct Frame {
    vector<PendingOp> ops;          // every live thread's pending op at this state (by tid)
    uint64_t enabled = 0;           // bit per tid
    uint64_t done = 0;              // threads explored from this state
    uint64_t backtrack = 0;         // threads that must be explored from this state
    uint64_t sleep = 0;             // sleep set on arrival
    uint64_t skipped = 0;           // candidates skipped because they exceed the bound
    int chosen = -1;                // -1: run abandoned here
    int preempt = 0;                // preemptions in the steps before this one
};

class Explorer {
public:
    explicit Explorer(const ExploreConfig& config);

    // prefix of choices for the next execution; false when the search is over
    bool nextExecution(vector<int>& prefix);

    // drive one forked execution through its pipes, then update the search
    void runExecution(int pid, int from_child, int to_child);

    const ExploreStats& stats() const { return st; }
    const ExploreConfig& config() const { return cfg; }

private:
    ExploreConfig cfg;
    ExploreStats st;
    vector<Frame> stack;
    bool started = false;
    bool use_sleep = false;
    bool use_dpor = false;
    double t_start = 0;
    int analyzed_from = 0;          // DPOR: states before this were analyzed in earlier runs

    // ---------------------------- SEARCH ----------------------------
    bool preemptsAt(int k, int tid) const;
    int newFrameChoice(Frame& f, int k);
    uint64_t sleepFor(const Frame& f, int k);
    bool stopNow();

    // ---------------------------- OUTCOMES ----------------------------
    void recordOutcome(int code, const string& finding);
    string saveFinding(const string& finding, size_t index);
    void fail(const string& msg);

    // ---------------------------- DPOR (explore/dpor.cpp) ----------------------------
    void dporAnalyze(const vector<PendingOp>& final_ops);
};

// bit for a thread id in a 64-bit set
inline uint64_t tidBit(int tid) { return 1ull << tid; }

// seconds on a monotonic clock
double nowSeconds();
