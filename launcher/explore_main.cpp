#include "launcher/explore_main.h"
#include "launcher/launcher.h"
#include "explore/summary.h"

#include <cstdio>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

// ============================= RUNNING AN EXPLORATION =============================

// explorer settings for one search over the program named by opts
ExploreConfig exploreConfigFrom(const Options& opts, const string& mode, int bound) {
    ExploreConfig ec;
    ec.mode = mode;
    ec.max_execs = opts.max_execs;
    ec.timeout_s = opts.timeout_s;
    ec.bound = bound;
    ec.stop_first = opts.stop_first;
    ec.program = opts.program;
    ec.prog_arg = opts.prog_arg;
    ec.rand_seed = opts.rand_seed;
    ec.out_dir = opts.out_dir;
    return ec;
}

// run a whole search, forking one child per execution; the parent stays single-threaded
ExploreStats exploreWithForks(const Options& opts, const ExploreConfig& ec) {
    if (!ec.out_dir.empty()) mkdir(ec.out_dir.c_str(), 0755);
    Explorer ex(ec);
    vector<int> prefix;
    while (ex.nextExecution(prefix)) {
        int to_child[2], from_child[2];
        if (pipe(to_child) != 0 || pipe(from_child) != 0) dieWith(EXIT_INTERNAL, "pipe failed");
        fflush(stdout);
        fflush(stderr);
        int pid = fork();
        if (pid < 0) dieWith(EXIT_INTERNAL, "fork failed");
        if (pid == 0) {
            close(to_child[1]);
            close(from_child[0]);
            Options child_opts = opts;
            child_opts.prog_arg = ec.prog_arg;
            KernelConfig kc = kernelConfigFrom(child_opts, false);
            kc.quiet = true;
            runChildWith(kc, new RemoteScheduler(prefix, to_child[0], from_child[1]));
        }
        close(to_child[0]);
        close(from_child[1]);
        ex.runExecution(pid, from_child[0], to_child[1]);
    }
    return ex.stats();
}

// sorted deadlock signatures of a search (failed checks are listed too)
set<string> findingSet(const ExploreStats& s) {
    set<string> out;
    for (const auto& kv : s.findings) out.insert(kv.first);
    return out;
}

// ============================= MODES =============================

// --crosscheck: run every mode and compare their signature sets
static int crosscheckMain(const Options& opts) {
    vector<string> modes;
    string cur;
    for (char ch : opts.crosscheck_modes + ",") {
        if (ch == ',') {
            if (!cur.empty()) modes.push_back(cur);
            cur.clear();
        }

        else {
            cur += ch;
        }
    }

    set<string> reference;
    bool all_same = true, all_complete = true;
    for (size_t i = 0; i < modes.size(); i++) {
        ExploreConfig ec = exploreConfigFrom(opts, modes[i], opts.bound);
        ExploreStats s = exploreWithForks(opts, ec);
        printf("%s\n", summaryLine(opts.program, ec, s).c_str());
        if (!s.error.empty()) {
            printf("result: ERROR in mode %s: %s\n", modes[i].c_str(), s.error.c_str());
            return EXIT_INTERNAL;
        }
        if (!s.complete) all_complete = false;
        set<string> got = findingSet(s);
        if (i == 0) reference = got;
        else if (got != reference) {
            all_same = false;
            for (const string& f : reference) {
                if (!got.count(f)) printf("  missing in %s: %s\n", modes[i].c_str(), f.c_str());
            }
            for (const string& f : got) {
                if (!reference.count(f)) printf("  extra in %s: %s\n", modes[i].c_str(), f.c_str());
            }
        }
    }
    for (const string& f : reference) printf("  finding %s\n", f.c_str());
    printf("crosscheck program=%s modes=%s signatures=%zu same=%s complete=%s\n", opts.program.c_str(),
           opts.crosscheck_modes.c_str(), reference.size(), all_same ? "yes" : "no", all_complete ? "yes" : "no");
    return all_same ? 0 : 1;
}

// --explore, --crosscheck and --fuzz
int exploreMain(const Options& opts) {
    if (opts.fuzz > 0) return fuzzMain(opts);
    if (opts.crosscheck) return crosscheckMain(opts);
    if (opts.iterate_bounds) return boundsMain(opts);

    ExploreConfig ec = exploreConfigFrom(opts, opts.mode, opts.bound);
    ExploreStats s = exploreWithForks(opts, ec);
    printExploration(opts.program, opts.self_path + " --sched scripted --script ", "", ec, s);
    if (!s.error.empty()) return EXIT_INTERNAL;
    return s.findings.empty() ? EXIT_FINISHED : EXIT_DEADLOCK;
}
