#include "explore/explorer.h"
#include "explore/dependence.h"
#include "sched/schedule_file.h"

#include <csignal>
#include <ctime>
#include <unistd.h>

// seconds on a monotonic clock
double nowSeconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

// lowest set bit as a tid, or -1
static int lowestTid(uint64_t set) {
    if (!set) return -1;
    return __builtin_ctzll(set);
}

// ============================= SETUP =============================

// check the mode name; sleep sets and DPOR are switched on by it
Explorer::Explorer(const ExploreConfig& config) : cfg(config) {
    use_sleep = cfg.mode == "sleep" || cfg.mode == "dpor+sleep";
    use_dpor = cfg.mode == "dpor" || cfg.mode == "dpor+sleep";
    if (cfg.mode != "brute" && !use_sleep && !use_dpor) fail("unknown exploration mode '" + cfg.mode + "'");
    if (use_dpor && cfg.bound >= 0) fail("preemption bounding is not combined with DPOR (it can lose deadlocks)");
}

// stop the search with an error message
void Explorer::fail(const string& msg) {
    if (st.error.empty()) st.error = msg;
    st.stop_reason = "error";
}

// ============================= SEARCH =============================

// choosing tid at step k would be a preemption: a switch away from a thread that is still enabled
bool Explorer::preemptsAt(int k, int tid) const {
    if (k == 0) return false;
    int prev = stack[k - 1].chosen;
    if (prev < 0 || prev == tid) return false;
    uint64_t enabled_now = k < (int)stack.size() ? stack[k].enabled : 0;
    return (enabled_now & tidBit(prev)) != 0;
}

// sleep set of a new frame k: threads asleep or already explored at k-1 whose op is independent of the step taken
uint64_t Explorer::sleepFor(const Frame& f, int k) {
    if (!use_sleep || k == 0) return 0;
    const Frame& p = stack[k - 1];
    uint64_t candidates = p.sleep | (p.done & ~tidBit(p.chosen));
    const PendingOp* taken = nullptr;
    for (const PendingOp& o : p.ops) {
        if (o.tid == p.chosen) taken = &o;
    }

    uint64_t result = 0;
    for (const PendingOp& o : p.ops) {
        if (!(candidates & tidBit(o.tid))) continue;
        if (!dependent(o, *taken)) result |= tidBit(o.tid);
    }
    if (result & ~f.enabled) st.sleep_anomalies++;
    return result & f.enabled;
}

// fallback choice in a new frame: the current thread if possible, else the lowest; -1 abandons the run
int Explorer::newFrameChoice(Frame& f, int k) {
    uint64_t cand = f.enabled & ~f.sleep;
    if (!cand) return -1;
    int prev = k > 0 ? stack[k - 1].chosen : -1;
    int c = (prev >= 0 && (cand & tidBit(prev))) ? prev : lowestTid(cand);
    if (cfg.bound >= 0) {
        bool preempt = prev >= 0 && c != prev && (f.enabled & tidBit(prev));
        if (f.preempt + (preempt ? 1 : 0) > cfg.bound) {
            st.bound_pruned++;
            return -1;
        }
    }
    return c;
}

// a cap, the timeout or the first finding ends the search early
bool Explorer::stopNow() {
    if (!st.stop_reason.empty()) return true;
    if (st.executions >= cfg.max_execs) st.stop_reason = "cap";
    else if (nowSeconds() - t_start > cfg.timeout_s) st.stop_reason = "timeout";
    else if (cfg.stop_first && st.deadlock_runs > 0) st.stop_reason = "first";
    return !st.stop_reason.empty();
}

// prefix of choices for the next execution; false when the search is over
bool Explorer::nextExecution(vector<int>& prefix) {
    prefix.clear();
    if (!started) {
        started = true;
        t_start = nowSeconds();
        return st.stop_reason.empty();
    }
    st.seconds = nowSeconds() - t_start;
    if (stopNow()) return false;

    for (int b = (int)stack.size() - 1; b >= 0; b--) {
        Frame& f = stack[b];
        uint64_t cand = f.backtrack & f.enabled & ~f.done & ~f.skipped;
        if (use_sleep) cand &= ~f.sleep;
        while (cand) {
            int c = lowestTid(cand);
            cand &= ~tidBit(c);
            if (cfg.bound >= 0 && f.preempt + (preemptsAt(b, c) ? 1 : 0) > cfg.bound) {
                f.skipped |= tidBit(c);
                continue;
            }
            f.chosen = c;
            f.done |= tidBit(c);
            stack.resize(b + 1);
            for (const Frame& g : stack) prefix.push_back(g.chosen);
            return true;
        }
    }
    st.complete = true;
    return false;
}

// drive one forked execution through its pipes, then update the search
void Explorer::runExecution(int pid, int from_child, int to_child) {
    size_t replay = stack.size();
    analyzed_from = replay;
    int k = 0;
    int code = -1;
    string finding;
    vector<PendingOp> final_ops;

    for (;;) {
        ExecMessage m;
        if (!readMessage(from_child, m)) break;
        vector<PendingOp> ops;
        uint64_t en = 0;
        for (const OpRec& r : m.ops) {
            ops.push_back({r.tid, r.op});
            if (r.enabled) en |= tidBit(r.tid);
            if (r.tid >= 64) fail("more than 64 threads");
        }

        if (m.type == 'E') {
            code = m.code;
            finding = m.finding;
            final_ops = ops;
            break;
        }

        if (k < (int)replay) {
            // replaying the prefix must reproduce exactly the recorded states
            const Frame& f = stack[k];
            bool same = f.enabled == en && f.ops.size() == ops.size();
            for (size_t i = 0; same && i < ops.size(); i++) {
                same = f.ops[i].tid == ops[i].tid && sameOp(f.ops[i].op, ops[i].op);
            }
            if (!same) {
                string want, got;
                for (const PendingOp& o : f.ops) want += " " + opString(o.tid, o.op);
                for (const PendingOp& o : ops) got += " " + opString(o.tid, o.op);
                fail(strf("replay mismatch at step %d (hidden nondeterminism or kernel bug): recorded%s; got%s",
                          k, want.c_str(), got.c_str()));
                kill(pid, SIGKILL);
                break;
            }
        }

        else {
            Frame f;
            f.ops = ops;
            f.enabled = en;
            if (k > 0) f.preempt = stack[k - 1].preempt + (k - 1 > 0 && preemptsAt(k - 1, stack[k - 1].chosen) ? 1 : 0);
            f.sleep = sleepFor(f, k);
            int c = newFrameChoice(f, k);
            f.chosen = c;
            if (c >= 0) {
                f.done = tidBit(c);
                f.backtrack = use_dpor ? tidBit(c) : f.enabled;
            }
            stack.push_back(f);
            if (!sendChoice(to_child, c >= 0 ? c : PICK_ABANDON)) break;
        }
        k++;
    }

    close(from_child);
    close(to_child);
    int exit_code = waitChild(pid);
    if (code < 0) code = exit_code;
    st.executions++;
    if ((long)stack.size() > st.max_depth) st.max_depth = stack.size();
    if (!st.error.empty()) return;

    recordOutcome(code, finding);
    if (use_dpor && st.error.empty()) dporAnalyze(final_ops);
}

// ============================= OUTCOMES =============================

// count the outcome; remember new findings and save a schedule for each
void Explorer::recordOutcome(int code, const string& finding) {
    switch (code) {
        case EXIT_FINISHED: st.finished_runs++; return;
        case EXIT_PRUNED: st.pruned_runs++; return;
        case EXIT_DEADLOCK: st.deadlock_runs++; break;
        case EXIT_CHECK: st.check_runs++; break;
        case EXIT_DIVERGENCE: fail("child could not follow its prefix (divergence): hidden nondeterminism?"); return;
        default: fail(strf("execution failed with exit code %d %s", code, finding.c_str())); return;
    }

    Finding& f = st.findings[finding];
    f.runs++;
    if (f.runs > 1) return;
    f.first_exec = st.executions;
    int pre = 0;
    for (int k = 1; k < (int)stack.size(); k++) {
        if (preemptsAt(k, stack[k].chosen)) pre++;
    }
    f.preemptions = pre;
    f.schedule_path = saveFinding(finding, st.findings.size());
}

// write the current execution as a schedule file; returns its path ("" if not saved)
string Explorer::saveFinding(const string& finding, size_t index) {
    if (cfg.out_dir.empty()) return "";
    ScheduleFile s;
    s.program = cfg.program;
    s.seed = cfg.rand_seed;
    s.prog_arg = cfg.prog_arg;
    s.finding = finding;
    s.comment = strf("found by --explore --mode %s%s at execution %ld", cfg.mode.c_str(),
                     cfg.bound >= 0 ? strf(" --bound %d", cfg.bound).c_str() : "", st.executions);
    for (const Frame& f : stack) {
        if (f.chosen < 0) break;
        s.choices.push_back(f.chosen);
        for (const PendingOp& o : f.ops) {
            if (o.tid == f.chosen) s.ops.push_back(opString(o.tid, o.op));
        }
    }
    string mode = cfg.mode == "dpor+sleep" ? "dpor_sleep" : cfg.mode;
    string path = strf("%s/%s.%s%s.%zu.sched", cfg.out_dir.c_str(), cfg.program.c_str(), mode.c_str(),
                       cfg.bound >= 0 ? strf(".b%d", cfg.bound).c_str() : "", index);
    if (!saveSchedule(path, s)) return "";
    return path;
}
