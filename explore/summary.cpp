#include "explore/summary.h"

#include <cstdio>

// one machine-readable summary line
string summaryLine(const string& program, const ExploreConfig& ec, const ExploreStats& s) {
    return strf("explore program=%s mode=%s bound=%s executions=%ld pruned=%ld bound_pruned=%ld deadlock_runs=%ld "
                "finished_runs=%ld findings=%zu complete=%s time_s=%.3f%s%s",
                program.c_str(), ec.mode.c_str(), ec.bound >= 0 ? strf("%d", ec.bound).c_str() : "-", s.executions,
                s.pruned_runs, s.bound_pruned, s.deadlock_runs, s.finished_runs, s.findings.size(),
                s.complete ? "yes" : "no", s.seconds, s.stop_reason.empty() ? "" : (" stop=" + s.stop_reason).c_str(),
                s.sleep_anomalies ? strf(" sleep_anomalies=%ld", s.sleep_anomalies).c_str() : "");
}

// print the summary, each finding and an honest one-line conclusion; prefix + schedule path +
// suffix is the command that replays a finding
void printExploration(const string& program, const string& replay_prefix, const string& replay_suffix,
                      const ExploreConfig& ec, const ExploreStats& s) {
    printf("%s\n", summaryLine(program, ec, s).c_str());
    for (const auto& kv : s.findings) {
        printf("  finding %s\n    runs=%ld first_execution=%ld preemptions=%d schedule=%s\n", kv.first.c_str(),
               kv.second.runs, kv.second.first_exec, kv.second.preemptions, kv.second.schedule_path.c_str());
    }
    if (!s.error.empty()) {
        printf("result: ERROR: %s\n", s.error.c_str());
        return;
    }
    if (!s.findings.empty()) {
        const Finding& first = s.findings.begin()->second;
        printf("result: %zu distinct finding(s). Replay one with:\n  %s%s%s\n", s.findings.size(), replay_prefix.c_str(),
               first.schedule_path.c_str(), replay_suffix.c_str());
        return;
    }
    if (s.complete && ec.bound < 0) {
        printf("result: explored all %ld schedules (up to equivalence for %s): no deadlock for this program and input\n",
               s.executions, ec.mode.c_str());
    }

    else if (s.complete) {
        printf("result: explored %ld schedules with at most %d preemptions: none found within bound %d\n",
               s.executions, ec.bound, ec.bound);
    }

    else {
        printf("result: explored %ld schedules, none found, stopped by %s (incomplete: not a proof)\n", s.executions,
               s.stop_reason.c_str());
    }
}

