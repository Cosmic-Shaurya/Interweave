#pragma once

#include "kernel/common.h"

// ============================= LAUNCHER OPTIONS =============================

struct Options {
    string self_path;               // argv[0], used in replay commands
    string program;                 // basename of argv[0]

    // ---------------------------- SINGLE RUN ----------------------------
    string sched = "rr";            // rr | random | scripted | pct | bounded | directed
    uint64_t seed = 0;              // scheduler seed (random, pct)
    uint64_t rand_seed = 0;         // seed of the per-thread iw_rand generators
    bool rand_seed_given = false;
    string prog_arg;                // fixed argument for iw_arg()
    bool prog_arg_given = false;
    string script;                  // schedule file for --sched scripted
    string log_path, trace_path, report_path, save_path;
    string lockdep;                 // lock order for the lockdep check, e.g. "0,1,2"
    int repeat = 0;                 // run seeds seed .. seed+repeat-1 and print a tally
    bool replay_check = false;      // with --repeat: record each run, replay it, compare logs
    bool quiet = false;
    int cpu = -2;                   // pin the launcher and its children to this CPU (-2 = current CPU, -1 = no pinning)

    // ---------------------------- PCT AND BOUNDED SCHEDULERS ----------------------------
    int pct_depth = 2;              // bug depth d: d-1 priority change points
    int pct_steps = 0;              // expected run length k (0 = measure with one round-robin run)
    int max_preemptions = 0;        // bound for --sched bounded

    // ---------------------------- EXPLORATION ----------------------------
    bool explore = false;
    string mode = "dpor";           // brute | sleep | dpor | dpor+sleep
    long max_execs = 2000000;       // execution cap
    double timeout_s = 600;         // wall-clock cap in seconds
    int bound = -1;                 // preemption bound (-1 = unbounded)
    bool iterate_bounds = false;    // run bound 0, 1, 2, ... up to --bound
    bool stop_first = false;        // stop at the first deadlock
    string out_dir = ".";           // where found schedules are written
    bool crosscheck = false;        // compare brute, sleep and dpor signature sets
    string crosscheck_modes = "brute,sleep,dpor";
    int fuzz = 0;                   // number of fuzzed programs (fuzz program only)
    uint64_t fuzz_seed = 1;
    int fuzz_first = 0;             // index of the first fuzzed program

    // ---------------------------- PREDICTION AND FIXES ----------------------------
    bool predict = false;
    int predict_runs = 20;          // clean runs to collect lock-order edges from
    string filters = "threads,gate";
    bool confirm = false;           // try to confirm each warning
    long confirm_budget = 20000;
    bool suggest_fix = false;
    string cycle_spec;              // directed scheduler target, e.g. "1:0>1,2:1>0"
    bool pct_trials = false;        // runs-to-first-deadlock measurement
    int trials = 0;
    long trial_cap = 100000;
};

// parse argv into opts; on error print a message and return false
bool parseOptions(int argc, char** argv, Options& opts);

// usage text
string usageText(const string& program);
