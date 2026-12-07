#include "launcher/explore_main.h"
#include "launcher/launcher.h"
#include "analyze/fix.h"
#include "kernel/event_log.h"

#include <cstdio>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

// ============================= CONFIRMATION =============================

// the finding is a deadlock in which every cycle thread holds its lock and waits for the next
static bool matchesCycle(const string& finding, const LockCycle& c) {
    if (finding.compare(0, 9, "deadlock ") != 0) return false;
    for (const LockEdge& e : c.edges) {
        string want = strf("|%d:m%d:", e.tid, e.to);
        size_t p = finding.find(want);
        if (p == string::npos) return false;
        size_t end = finding.find('|', p + 1);
        string held = finding.substr(p + want.size(), end == string::npos ? string::npos : end - p - want.size());
        string m = strf("m%d", e.from);
        bool has = false;
        size_t q = 0;
        while ((q = held.find(m, q)) != string::npos) {
            size_t after = q + m.size();
            if (after == held.size() || held[after] == '+') has = true;
            q = after;
        }
        if (!has) return false;
    }
    return true;
}

// "--cycle" spec for the directed scheduler: tid:held>wanted per edge
static string cycleSpec(const LockCycle& c) {
    string s;
    for (const LockEdge& e : c.edges) s += strf("%s%d:%d>%d", s.empty() ? "" : ",", e.tid, e.from, e.to);
    return s;
}

struct Confirmation {
    string status = "unconfirmed";  // confirmed | infeasible | unconfirmed
    int directed_runs = -1;         // runs of the directed scheduler until the deadlock (-1: not reached)
    long search_execs = -1;         // DPOR executions until a matching deadlock (-1: none)
    bool search_complete = false;
    string schedule;
};

// try the directed scheduler, then a budgeted DPOR search, for a schedule that realises the cycle
static Confirmation confirmCycle(const Options& opts, const LockCycle& c, int index) {
    Confirmation r;
    string path = strf("%s/%s.predict.%d.sched", opts.out_dir.c_str(), opts.program.c_str(), index);
    for (int seed = 0; seed < 20; seed++) {
        Options o = opts;
        o.sched = "directed";
        o.cycle_spec = cycleSpec(c);
        o.quiet = true;
        o.log_path = o.trace_path = o.report_path = "";
        o.save_path = path;
        if (runOnceForked(o, seed, true) != EXIT_DEADLOCK) continue;
        ScheduleFile s;
        string err;
        if (loadSchedule(path, s, err) && matchesCycle(s.finding, c)) {
            r.directed_runs = seed + 1;
            r.status = "confirmed";
            r.schedule = path;
            break;
        }
    }

    // general search for comparison (and as the fallback when the directed attempts fail)
    Options o = opts;
    o.max_execs = opts.confirm_budget;
    ExploreConfig ec = exploreConfigFrom(o, "dpor", -1);
    ec.out_dir = opts.out_dir + "/predict_search";
    ExploreStats s = exploreWithForks(o, ec);
    r.search_complete = s.complete;
    for (const auto& kv : s.findings) {
        if (!matchesCycle(kv.first, c)) continue;
        if (r.search_execs < 0 || kv.second.first_exec < r.search_execs) {
            r.search_execs = kv.second.first_exec;
            if (r.status != "confirmed") r.schedule = kv.second.schedule_path;
        }
    }
    if (r.status != "confirmed") {
        if (r.search_execs > 0) r.status = "confirmed";
        else if (s.complete) r.status = "infeasible";
    }
    return r;
}

// ============================= PREDICTION =============================

// --predict: lock-order graph from clean runs, cycle warnings, optional confirmation and fix
int predictMain(const Options& opts) {
    mkdir(opts.out_dir.c_str(), 0755);
    string log_path = strf("/tmp/interweave_predict_%d.log", (int)getpid());
    LockGraph g;
    int clean = 0, skipped = 0;
    for (int r = 0; r < opts.predict_runs; r++) {
        Options o = opts;
        o.sched = r == 0 ? "rr" : "random";
        o.quiet = true;
        o.log_path = log_path;
        o.trace_path = o.report_path = "";
        o.save_path = log_path + ".sched";
        int code = runOnceForked(o, opts.seed + r - 1, true);
        string text;
        if (code == EXIT_FINISHED && readTextFile(log_path, text)) {
            addLogToGraph(g, text);
            clean++;
        }

        else {
            skipped++;          // prediction uses only runs that finished normally
        }
    }
    unlink(log_path.c_str());
    unlink((log_path + ".sched").c_str());

    CycleFilters f = parseFilters(opts.filters);
    vector<LockCycle> cycles = findCycles(g, f);
    int confirmed = 0, infeasible = 0, unconfirmed = 0;
    for (size_t i = 0; i < cycles.size(); i++) {
        const LockCycle& c = cycles[i];
        string line = strf("warning %zu cycle=%s witness=%s", i + 1, cycleName(c).c_str(), cycleEdges(c).c_str());
        if (opts.confirm) {
            Confirmation r = confirmCycle(opts, c, i + 1);
            line += strf(" status=%s directed_runs=%d search_execs=%ld search_complete=%s", r.status.c_str(),
                         r.directed_runs, r.search_execs, r.search_complete ? "yes" : "no");
            if (!r.schedule.empty()) line += " schedule=" + r.schedule;
            if (r.status == "confirmed") confirmed++;
            else if (r.status == "infeasible") infeasible++;
            else unconfirmed++;
        }
        printf("%s\n", line.c_str());
    }
    printf("predict program=%s clean_runs=%d skipped_runs=%d edges=%zu warnings=%zu filters=%s", opts.program.c_str(),
           clean, skipped, g.edges.size(), cycles.size(), opts.filters.c_str());
    if (opts.confirm) printf(" confirmed=%d infeasible=%d unconfirmed=%d", confirmed, infeasible, unconfirmed);
    printf("\n");
    if (clean == 0) printf("result: no run finished normally, nothing to predict from\n");

    if (opts.suggest_fix) {
        FixSuggestion fx = suggestFix(g);
        printf("fix acyclic=%s found=%s removed_edges=%zu data_dependent=%s\n", fx.acyclic ? "yes" : "no",
               fx.found ? "yes" : "no", fx.removed.size(), fx.data_dependent ? "yes" : "no");
        for (const string& l : fx.lines) printf("  %s\n", l.c_str());
    }
    return confirmed > 0 ? EXIT_DEADLOCK : EXIT_FINISHED;
}
