#include "launcher/explore_main.h"
#include "launcher/launcher.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <unistd.h>

// ============================= BOUNDED EXPLORATION =============================

// --iterate-bounds: explore with preemption bound 0, 1, ..., --bound (default 3) on brute force
// or sleep sets; reports each finding at the smallest bound where it appears
int boundsMain(const Options& opts) {
    string mode = opts.mode == "sleep" ? "sleep" : "brute";
    if (opts.mode != "brute" && opts.mode != "sleep" && opts.mode != "dpor") {
        fprintf(stderr, "interweave: bounded exploration runs on brute or sleep, not %s\n", opts.mode.c_str());
        return EXIT_INTERNAL;
    }
    int max_bound = opts.bound >= 0 ? opts.bound : 3;
    if (mode == "sleep") {
        // measured in results/search.md: sleep sets prune schedules whose equivalent lies outside the bound
        printf("warning: sleep sets under a preemption bound can miss deadlocks within the bound; "
               "use --mode brute for bounded claims\n");
    }
    map<string, int> min_bound;
    long total = 0, to_first = -1;
    bool all_complete = true;

    for (int k = 0; k <= max_bound; k++) {
        ExploreConfig ec = exploreConfigFrom(opts, mode, k);
        ExploreStats s = exploreWithForks(opts, ec);
        printf("%s\n", summaryLine(opts.program, ec, s).c_str());
        if (!s.error.empty()) {
            printf("result: ERROR: %s\n", s.error.c_str());
            return EXIT_INTERNAL;
        }
        if (!s.complete) all_complete = false;
        for (const auto& kv : s.findings) {
            if (min_bound.count(kv.first)) continue;
            min_bound[kv.first] = k;
            printf("  found within bound %d: %s (schedule %s)\n", k, kv.first.c_str(), kv.second.schedule_path.c_str());
            if (to_first < 0) to_first = total + kv.second.first_exec;
        }
        total += s.executions;
        if (opts.stop_first && !min_bound.empty()) break;
    }
    for (const auto& kv : min_bound) printf("min_preemptions %d %s\n", kv.second, kv.first.c_str());
    printf("bounds program=%s mode=%s max_bound=%d findings=%zu total_executions=%ld executions_to_first=%ld complete=%s\n",
           opts.program.c_str(), mode.c_str(), max_bound, min_bound.size(), total, to_first,
           all_complete ? "yes" : "no");
    if (min_bound.empty()) {
        printf("result: none found within bound %d (%s)\n", max_bound,
               all_complete ? "every schedule with at most that many preemptions was explored" : "incomplete");
    }
    return min_bound.empty() ? EXIT_FINISHED : EXIT_DEADLOCK;
}

// ============================= RUNS TO FIRST DEADLOCK =============================

// steps and threads of one round-robin run (used to set PCT's k and report its bound)
static void measureRun(const Options& opts, int& steps, int& threads) {
    Options o = opts;
    o.sched = "rr";
    o.quiet = true;
    o.log_path = o.trace_path = o.report_path = "";
    o.save_path = strf("/tmp/interweave_measure_%d.sched", (int)getpid());
    runOnceForked(o, 0, true);
    ScheduleFile s;
    string err;
    steps = 1;
    threads = 1;
    if (loadSchedule(o.save_path, s, err)) {
        steps = max(1, (int)s.choices.size());
        for (int t : s.choices) threads = max(threads, t + 1);
    }
    unlink(o.save_path.c_str());
}

// --trials N: for each trial, run seeds until the first deadlock (at most --trial-cap runs);
// prints median runs to first deadlock and the overall hit rate
int trialsMain(const Options& opts) {
    Options o = opts;
    int steps = 0, threads = 0;
    measureRun(opts, steps, threads);
    if (o.sched == "pct" && o.pct_steps <= 0) o.pct_steps = steps;

    vector<long> runs;
    long total_runs = 0, total_hits = 0;
    int found = 0;
    for (int t = 0; t < opts.trials; t++) {
        long needed = -1;
        for (long j = 0; j < opts.trial_cap; j++) {
            uint64_t seed = opts.seed + (uint64_t)t * 1000003ull + j;
            int code = runOnceForked(o, seed, false);
            total_runs++;
            if (code == EXIT_DEADLOCK) {
                total_hits++;
                needed = j + 1;
                break;
            }
            if (code != EXIT_FINISHED) {
                fprintf(stderr, "interweave: trial run exited with %d\n", code);
                return EXIT_INTERNAL;
            }
        }
        if (needed > 0) found++;
        runs.push_back(needed > 0 ? needed : opts.trial_cap + 1);    // censored at the cap
    }
    sort(runs.begin(), runs.end());
    long median = runs.empty() ? 0 : runs[runs.size() / 2];
    long p90 = runs.empty() ? 0 : runs[(runs.size() * 9) / 10 >= runs.size() ? runs.size() - 1 : (runs.size() * 9) / 10];
    string med = median > opts.trial_cap ? strf(">%ld", opts.trial_cap) : strf("%ld", median);
    string p90s = p90 > opts.trial_cap ? strf(">%ld", opts.trial_cap) : strf("%ld", p90);

    string extra;
    if (o.sched == "pct") {
        double bound = 1.0 / (threads * pow((double)steps, o.pct_depth - 1));
        extra = strf(" depth=%d steps=%d threads=%d pct_bound=%.2e", o.pct_depth, o.pct_steps, threads, bound);
    }
    if (o.sched == "bounded") extra = strf(" max_preemptions=%d", o.max_preemptions);
    printf("trials program=%s sched=%s%s trials=%d found=%d median_runs=%s p90_runs=%s cap=%ld hit_rate=%.4f\n",
           opts.program.c_str(), o.sched.c_str(), extra.c_str(), opts.trials, found, med.c_str(), p90s.c_str(),
           opts.trial_cap, total_runs ? (double)total_hits / total_runs : 0.0);
    return EXIT_FINISHED;
}
