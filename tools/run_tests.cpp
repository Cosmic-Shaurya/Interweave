// ============================= TEST RUNNER =============================
// full test suite: unit tests, per-step checks and the determinism test. Run from anywhere after make.
// Usage: build/tools/run_tests [section...]   sections: step1 ... step9 determinism (default: all)

#include "tools/benchlist.h"
#include "tools/sh.h"

string B;                    // absolute path of the build folder
string root;                 // absolute path of the project folder
string T;                    // temp files go to the Linux filesystem: /mnt/c is slow
int pass_count = 0;
int fail_count = 0;
vector<string> sections;
string shim;

// the section was asked for (or no sections were named)
bool want(const string& name) {
    return sections.empty() || find(sections.begin(), sections.end(), name) != sections.end();
}

// record a passing check
void pass(const string& name) {
    pass_count++;
    printf("PASS  %s\n", name.c_str());
}

// record a failing check with a reason
void fail(const string& name, const string& why) {
    fail_count++;
    printf("FAIL  %s  (%s)\n", name.c_str(), why.c_str());
}

// first 300 bytes of a text, like head -c 300
string head300(const string& s) {
    return s.substr(0, 300);
}

// run a command and check its exit code
void expectCode(const string& name, int want_code, const vector<string>& args, const Env& env = {}) {
    Result r = run(args, env, true);
    if (r.code == want_code) pass(name);
    else fail(name, "exit " + to_string(r.code) + ", want " + to_string(want_code) + ": " + head300(r.out));
}

// run a command and check that a line of its output matches a grep -E pattern
void expectOut(const string& name, const string& pat, const vector<string>& args, const Env& env = {}) {
    Result r = run(args, env, true);
    if (grepQ(r.out, pat)) pass(name);
    else fail(name, "no match for /" + pat + "/ in: " + head300(r.out));
}

// run a command, ignoring its output; return the exit code
int runQuiet(const vector<string>& args, const Env& env = {}) {
    return run(args, env, true).code;
}

// absolute path of a file in the project, for programs that run in the temp folder
string abs(const string& p) {
    return root + "/" + p;
}

// the path of a built program, e.g. bin("bench/lock_inversion_2")
string bin(const string& p) {
    return B + "/" + p;
}

// ============================= STEP 1: KERNEL CORE =============================

void step1() {
    expectOut("mutual exclusion: counter correct under 1000 random seeds", "runs=1000 finished=1000 deadlock=0 divergence=0 error=0 pruned=0 check=0",
              {bin("tests/counter"), "--sched", "random", "--seed", "0", "--repeat", "1000"});
    expectOut("negative control: counter without lock loses updates", "check=[1-9]",
              {bin("tests/counter_nolock"), "--sched", "random", "--seed", "0", "--repeat", "200"});
    expectOut("trylock: result matches mutex state under 1000 seeds", "runs=1000 finished=1000 .*check=0",
              {bin("tests/trylock"), "--sched", "random", "--seed", "0", "--repeat", "1000"});
    expectCode("trylock under round-robin", 0, {bin("tests/trylock"), "--sched", "rr"});
    expectOut("spawn: tids, arguments and nested spawn under 1000 seeds", "runs=1000 finished=1000 .*check=0",
              {bin("tests/spawn"), "--sched", "random", "--seed", "0", "--repeat", "1000"});
    expectCode("spawn under round-robin", 0, {bin("tests/spawn")});
    expectCode("lock_inversion_2 completes under round-robin", 0,
               {bin("bench/lock_inversion_2"), "--sched", "rr", "--quiet", "--save", T + "/li2_rr.sched"});
    expectOut("lock_inversion_2 completes under 1000 random seeds (finishes or deadlocks, never hangs)",
              "runs=1000 finished=[0-9]+ deadlock=[0-9]+ divergence=0 error=0",
              {bin("bench/lock_inversion_2"), "--sched", "random", "--seed", "0", "--repeat", "1000"});
    expectCode("unknown option is an internal error", 12, {bin("bench/lock_inversion_2"), "--bogus"});
}

// ============================= STEP 2: PRIMITIVES AND REPLAY =============================

// the per-thread iw_rand draws of one run, ordered by thread id (what the schedule must not change)
string randDraws(const string& log_text) {
    vector<pair<long long, string>> rows;
    for (auto& l : splitLines(log_text)) {
        vector<string> f = splitOn(l, '\t');
        if (f.size() >= 5 && f[2] == "RAND") rows.push_back({atoll(f[1].c_str()), f[1] + " " + f[4]});
    }
    stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    string out;
    for (auto& r : rows) out += r.second + "\n";
    return out;
}

void step2() {
    for (string p : {"cond_wakeup", "sem_pc", "join"}) {
        expectOut(p + ": correct under 1000 random seeds", "runs=1000 finished=1000 deadlock=0 divergence=0 error=0 pruned=0 check=0",
                  {bin("tests/" + p), "--sched", "random", "--seed", "0", "--repeat", "1000"});
        expectCode(p + " under round-robin", 0, {bin("tests/" + p), "--sched", "rr"});
    }
    expectCode("unlock of a mutex not held is a program error", 12, {bin("tests/misuse_unlock")});

    // record and replay every run byte for byte, 1000 seeds per program, under rr and random
    for (string p : {"tests/counter", "tests/trylock", "tests/spawn", "tests/cond_wakeup", "tests/sem_pc", "tests/join", "tests/rand_time", "bench/lock_inversion_2"}) {
        string name = filesystem::path(p).filename().string();
        expectOut("replay " + name + ": 1000 random seeds, zero divergence", "runs=1000 identical=1000 divergence=0 mismatched=0 error=0",
                  {bin(p), "--sched", "random", "--seed", "0", "--repeat", "1000", "--replay-check", "--out", T});
        expectOut("replay " + name + ": round-robin, zero divergence", "runs=1 identical=1 divergence=0",
                  {bin(p), "--sched", "rr", "--repeat", "1", "--replay-check", "--out", T});
    }

    // per-thread iw_rand draws do not depend on the schedule
    string ref;
    int same = 0;
    for (int s = 1; s <= 50; s++) {
        runQuiet({bin("tests/rand_time"), "--sched", "random", "--seed", to_string(s), "--rand-seed", "9", "--quiet", "--log", T + "/rand.log", "--save", T + "/rand.sched"});
        string h = randDraws(readFile(T + "/rand.log"));
        if (ref.empty()) ref = h;
        if (h == ref) same++;
    }
    if (same == 50) pass("iw_rand: per-thread draws identical under 50 schedules");
    else fail("iw_rand per-thread draws", to_string(same) + "/50 identical");

    // divergence: alter a recorded schedule and the replayer must report it (exit 11)
    string li2 = bin("bench/lock_inversion_2");
    runQuiet({li2, "--sched", "random", "--seed", "0", "--quiet", "--save", T + "/div.sched"});
    string div = readFile(T + "/div.sched");
    writeFile(T + "/div_tid.sched", sedSub(div, "^choices ([0-9]*) ([0-9]*) ([0-9]*)", "choices \\1 \\2 7"));
    expectCode("divergence: scripted tid not enabled", 11, {li2, "--sched", "scripted", "--script", T + "/div_tid.sched", "--quiet"});
    writeFile(T + "/div_op.sched", sedSub(div, "^ops ([^ ]*) ([^ ]*) 0:SPAWN:t1", "ops \\1 \\2 0:SPAWN:t9"));
    expectCode("divergence: recorded pending op differs", 11, {li2, "--sched", "scripted", "--script", T + "/div_op.sched", "--quiet"});
    string no_ops = joinLines(grepLines(div, "^ops", true)) + "\n";
    writeFile(T + "/div_long.sched", sedSub(no_ops, "^choices .*", "& 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0"));
    expectCode("divergence: run ends before the schedule does", 11, {li2, "--sched", "scripted", "--script", T + "/div_long.sched", "--quiet"});
    writeFile(T + "/div_find.sched", sedSub(div, "^finding .*", "finding finished"));
    int orig = runQuiet({li2, "--sched", "scripted", "--script", T + "/div.sched", "--quiet"});
    if (orig == 10) expectCode("divergence: different outcome than recorded", 11, {li2, "--sched", "scripted", "--script", T + "/div_find.sched", "--quiet"});
    else fail("divergence setup", "seed 0 should deadlock, got " + to_string(orig));
    expectCode("unaltered schedule replays the deadlock", 10, {li2, "--sched", "scripted", "--script", T + "/div.sched", "--quiet"});
}

// ============================= STEP 3: DETECTION AND BENCHMARKS =============================

void step3() {
    string d = T + "/d.sched";
    expectOut("detector: self-relock is a cycle of length one", "signature lock_cycle\\|0:m0:m0", {bin("tests/self_relock"), "--save", d});
    expectOut("detector: two threads joining each other form a wait-for cycle", "signature lock_cycle\\|1:t2:-\\|2:t1:-", {bin("tests/join_cycle"), "--save", d});
    expectOut("detector: waiting for a lock held by a finished thread is stuck_other", "signature stuck_other\\|0:m0:-", {bin("tests/abandoned_lock"), "--save", d});
    expectOut("detector: cycle noted when it forms, reported when nothing can run", "at step 17, wait-for cycle formed at step 9",
              {bin("tests/cycle_then_work"), "--sched", "rr", "--save", d});
    expectOut("detector: 3-thread cycle report marks every thread in_cycle", "t2 +holds m1 .*in_cycle=yes",
              {bin("bench/lock_inversion_3_small"), "--sched", "scripted", "--script", abs("bench/schedules/lock_inversion_3_small.sched"), "--save", d});
    expectOut("detector: nested monitor sub-type", "kind=lost_signal \\(nested_monitor\\)",
              {bin("bench/cond_nested_monitor"), "--sched", "scripted", "--script", abs("bench/schedules/cond_nested_monitor.sched"), "--save", d});
    expectOut("report names the schedule file and a replay command", "replay .*--sched scripted --script " + d, {bin("bench/sem_zero"), "--save", d});
    expectCode("a saved deadlock schedule replays to the same deadlock", 10, {bin("bench/sem_zero"), "--sched", "scripted", "--script", d, "--quiet"});

    // every buggy benchmark reports its known deadlock when its hand-written schedule is replayed;
    // the scripted scheduler exits 11 unless the run ends with exactly the recorded finding
    for (auto& f : globSorted("bench/schedules", "", ".sched")) {
        string n = filesystem::path(f).stem().string();
        string sig = sedStr(readFile(f), "^finding deadlock ", "");
        string base = n;
        string variant = "full";
        if (base.size() > 6 && base.compare(base.size() - 6, 6, "_small") == 0) {
            base = base.substr(0, base.size() - 6);
            variant = "small";
        }
        vector<string> expected = splitLines(readFile("bench/expected/" + base + ".txt"));
        if (find(expected.begin(), expected.end(), variant + " " + sig) != expected.end())
            expectCode("scripted deadlock " + n + " reported as " + splitOn(sig, '|')[0], 10,
                       {bin("bench/" + n), "--sched", "scripted", "--script", abs(f), "--quiet", "--save", d});
        else fail("scripted deadlock " + n, "finding '" + sig + "' is not listed in bench/expected/" + base + ".txt");
    }

    // no control is flagged under round-robin or 1000 random seeds
    for (auto& c : CONTROLS) {
        for (string v : {c, c + "_small"}) {
            expectCode("control " + v + ": round-robin finishes", 0, {bin("bench/" + v), "--sched", "rr", "--quiet"});
            expectOut("control " + v + ": 1000 random seeds, no deadlock", "runs=1000 finished=1000 deadlock=0 divergence=0 error=0 pruned=0 check=0",
                      {bin("bench/" + v), "--sched", "random", "--seed", "0", "--repeat", "1000"});
        }
    }
}

// ============================= STEP 4: EXHAUSTIVE EXPLORATION AND SLEEP SETS =============================

// the signatures listed in bench/expected/<base>.txt for a variant ("small" or "full"), sorted, without "none"
vector<string> knownSignatures(const string& base, const string& variant) {
    vector<string> out;
    for (auto& l : grepLines(readFile("bench/expected/" + base + ".txt"), "^" + variant + " "))
        if (word(l, 2) != "none") out.push_back(word(l, 2));
    return sortedLines(out);
}

void step4() {
    expectCode("unit: independence relation", 0, {bin("tests/unit_dependence")});
    for (auto& v : smallSet()) {
        string base = v.substr(0, v.size() - 6);
        string cc = run({bin("bench/" + v), "--crosscheck", "--modes", "brute,sleep", "--out", T + "/x"}, {}, true).out;
        vector<string> found = sortedLines(sedP(cc, "^  finding deadlock ", ""));
        vector<string> known = knownSignatures(base, "small");
        if (!grepQ(cc, "same=yes complete=yes")) {
            vector<string> why = grepLines(cc, "crosscheck|missing|extra|ERROR");
            if (why.size() > 3) why.resize(3);
            fail("brute vs sleep on " + v, joinLines(why));
        }
        else if (found != known)
            fail("brute force on " + v + " finds exactly the known deadlocks", "found " + to_string(found.size()) + ", known " + to_string(known.size()));
        else pass("brute force terminates on " + v + ", finds its " + to_string(known.size()) + " known deadlock(s), sleep sets match");
    }
    expectOut("explorer: replay mismatch from hidden nondeterminism aborts loudly", "result: ERROR: replay mismatch at step",
              {bin("tests/nondet"), "--explore", "--mode", "brute", "--out", T + "/x"});
    expectCode("explorer: hidden nondeterminism exits 12", 12, {bin("tests/nondet"), "--explore", "--mode", "brute", "--out", T + "/x"});
    expectOut("explorer: execution cap gives an honest incomplete answer", "stopped by cap \\(incomplete: not a proof\\)",
              {bin("bench/contention_small"), "--explore", "--mode", "brute", "--max-execs", "10", "--out", T + "/x"});
    expectOut("explorer: a complete search with no deadlock says so", "explored all [0-9]+ schedules .*no deadlock",
              {bin("bench/dining_ordered_small"), "--explore", "--mode", "sleep", "--out", T + "/x"});
    runQuiet({bin("bench/cond_wrong_predicate_small"), "--explore", "--mode", "sleep", "--out", T + "/x"});
    for (auto& f : globSorted(T + "/x", "cond_wrong_predicate_small.sleep.", ".sched"))
        expectCode("explorer: saved schedule " + filesystem::path(f).filename().string() + " replays its deadlock", 10,
                   {bin("bench/cond_wrong_predicate_small"), "--sched", "scripted", "--script", f, "--quiet"});
}

// ============================= STEP 5: DPOR =============================

void step5() {
    for (auto& v : smallSet())
        expectOut("DPOR and DPOR+sleep match brute force on " + v, "same=yes complete=yes",
                  {bin("bench/" + v), "--crosscheck", "--modes", "brute,dpor,dpor+sleep", "--out", T + "/x"});
    // full variants: DPOR alone, every known signature and nothing else
    for (string b : {"lock_inversion_3", "bank_transfer", "dining_naive_2", "dining_naive_3", "cond_wrong_predicate", "cond_nested_monitor"}) {
        string dp = run({bin("bench/" + b), "--explore", "--mode", "dpor", "--out", T + "/x"}, {}, true).out;
        vector<string> found = sortedLines(sedP(dp, "^  finding deadlock ", ""));
        vector<string> known = knownSignatures(b, "full");
        if (grepQ(dp, "complete=yes") && found == known)
            pass("DPOR on full " + b + ": complete, exactly the " + to_string(known.size()) + " known deadlock(s)");
        else fail("DPOR on full " + b, splitLines(dp).empty() ? "" : splitLines(dp)[0]);
    }
    expectOut("fuzzer: 25 random programs, brute force = sleep = DPOR = DPOR+sleep", "programs=25 compared=25 same=25 differ=0 skipped=0",
              {bin("tests/fuzz_prog"), "--fuzz", "25", "--fuzz-seed", "1"});
    expectOut("bounding is refused on top of DPOR", "not combined with DPOR",
              {bin("bench/lock_inversion_2"), "--explore", "--mode", "dpor", "--bound", "1", "--out", T + "/x"});
}

// ============================= STEP 6: BOUNDED AND RANDOMIZED SEARCH =============================

void step6() {
    string d3 = bin("bench/dining_naive_3");
    expectOut("bounded exploration: dining_naive_3 deadlock needs exactly 1 preemption", "min_preemptions 1 deadlock lock_cycle",
              {d3, "--iterate-bounds", "--bound", "2", "--out", T + "/x"});
    expectOut("bounded exploration: none within bound 0 is an exhaustive claim", "none found within bound 0 \\(every schedule",
              {d3, "--iterate-bounds", "--bound", "0", "--out", T + "/x"});
    expectOut("sleep sets + bound warn that they can miss deadlocks within the bound", "warning: sleep sets under a preemption bound",
              {bin("bench/lock_inversion_2_small"), "--iterate-bounds", "--bound", "2", "--mode", "sleep", "--out", T + "/x"});
    expectOut("measured: sleep sets + bound overstate lock_inversion_3_small's minimum (2, brute says 1)", "min_preemptions 2 deadlock",
              {bin("bench/lock_inversion_3_small"), "--iterate-bounds", "--bound", "2", "--mode", "sleep", "--out", T + "/x"});
    expectOut("bounded scheduler k=0 never deadlocks on a program verified to bound 0", "runs=3000 finished=3000 deadlock=0",
              {d3, "--sched", "bounded", "--max-preemptions", "0", "--repeat", "3000"});
    expectOut("bounded scheduler k=1 does reach the deadlock", "deadlock=[1-9]", {d3, "--sched", "bounded", "--max-preemptions", "1", "--repeat", "3000"});
    expectOut("PCT d=2 finds the 2-lock inversion in every trial", "found=10 ",
              {bin("bench/lock_inversion_2"), "--trials", "10", "--sched", "pct", "--pct-depth", "2", "--trial-cap", "2000"});
    expectOut("uniform random finds the 2-lock inversion in every trial", "found=10 ",
              {bin("bench/lock_inversion_2"), "--trials", "10", "--sched", "random", "--trial-cap", "2000"});
    for (string s : {"pct", "bounded"})
        expectOut("replay: " + s + " scheduler, 300 seeds, zero divergence", "runs=300 identical=300 divergence=0",
                  {d3, "--sched", s, "--max-preemptions", "2", "--repeat", "300", "--replay-check", "--out", T});
}

// ============================= STEP 7: PREDICTION AND DIRECTED CONFIRMATION =============================

void step7() {
    for (string b : {"lock_inversion_2", "lock_inversion_3", "bank_transfer", "dining_naive_2", "dining_naive_3", "dining_naive_4"}) {
        expectOut("predict + confirm " + b + " from clean runs, replayable schedule", "warnings=1 .*confirmed=1 infeasible=0 unconfirmed=0",
                  {bin("bench/" + b), "--predict", "--confirm", "--out", T + "/x"});
        string sched = T + "/x/" + b + ".predict.1.sched";
        if (!exists(sched)) sched = "";
        expectCode("confirmed " + b + " schedule replays the deadlock", 10, {bin("bench/" + b), "--sched", "scripted", "--script", sched, "--quiet"});
    }
    expectOut("gate filter removes the gated inversion", "warnings=0", {bin("bench/pred_gate_lock"), "--predict", "--filters", "threads,gate", "--out", T + "/x"});
    expectOut("without filters the gated inversion is warned", "warnings=1", {bin("bench/pred_gate_lock"), "--predict", "--filters", "none", "--out", T + "/x"});
    expectOut("distinct-thread filter removes a one-thread cycle", "warnings=0", {bin("bench/pred_same_thread"), "--predict", "--filters", "threads", "--out", T + "/x"});
    expectOut("lifetime filter removes an inversion separated by join", "warnings=0",
              {bin("bench/pred_join_order"), "--predict", "--filters", "threads,gate,lifetime", "--out", T + "/x"});
    expectOut("semaphore-ordered inversion: warning confirmed infeasible", "confirmed=0 infeasible=1",
              {bin("bench/pred_sem_handshake"), "--predict", "--confirm", "--out", T + "/x"});
}

// ============================= STEP 8: RESOLUTION =============================

void step8() {
    expectOut("fix suggestion: global order m0 < m1 for lock_inversion_2", "global lock order: m0 < m1",
              {bin("bench/lock_inversion_2"), "--predict", "--suggest-fix", "--out", T + "/x"});
    expectOut("fix suggestion: bank transfer order is data-dependent", "data_dependent=yes",
              {bin("bench/bank_transfer"), "--predict", "--suggest-fix", "--out", T + "/x"});
    for (auto& f : FIXED) {
        expectOut("fixed " + f + ": complete DPOR exploration finds no deadlock", "findings=0 complete=yes",
                  {bin("bench/" + f), "--explore", "--mode", "dpor", "--out", T + "/x"});
        expectOut("fixed " + f + ": no lock-order cycle", "warnings=0", {bin("bench/" + f), "--predict", "--filters", "none", "--out", T + "/x"});
    }
    expectOut("lockdep reports the violating acquisition", "lockdep: step 10 t2 takes m0 \\(rank 0\\) while holding m1",
              {bin("bench/lock_inversion_2"), "--lockdep", "0,1", "--sched", "rr", "--save", T + "/x/ld.sched"});
}

// ============================= STEP 9: PTHREAD SHIM AND TRACE VIEW =============================

void step9() {
    expectOut("unmodified demo runs normally without the shim", "inversion: done", {bin("demo/inversion")});
    for (string d : {"inversion", "philosophers", "lost_wakeup"}) {
        removeFiles(globSorted(T + "/x", d + ".dpor.", ".sched"));
        expectCode("shim explore finds the deadlock in unmodified " + d, 10, {bin("demo/" + d)},
                   {{"FAKEOS_MODE", "explore"}, {"FAKEOS_OUT", T + "/x"}, {"LD_PRELOAD", shim}});
        string s = T + "/x/" + d + ".dpor.1.sched";
        int ok = 0;
        for (int i = 1; i <= 20; i++) {
            string log = T + "/shim_" + to_string(i) + ".log";
            int code = runQuiet({bin("demo/" + d)}, {{"FAKEOS_MODE", "replay"}, {"FAKEOS_SCRIPT", s}, {"FAKEOS_LOG", log}, {"LD_PRELOAD", shim}});
            if (code == 10 && readFile(T + "/shim_1.log") == readFile(log)) ok++;
        }
        if (ok == 20) pass("shim replay of " + d + ": 20/20 deadlock with identical logs");
        else fail("shim replay of " + d, to_string(ok) + "/20");
    }
    expectOut("shim run under rr with outputs", "philosophers: everyone ate", {bin("demo/philosophers")}, {{"FAKEOS_MODE", "run"}, {"LD_PRELOAD", shim}});
    runQuiet({bin("demo/inversion")}, {{"FAKEOS_MODE", "replay"}, {"FAKEOS_SCRIPT", T + "/x/inversion.dpor.1.sched"}, {"FAKEOS_LOG", T + "/inv.log"}, {"LD_PRELOAD", shim}});
    expectOut("trace view highlights the final wait-for cycle", ">>> wait-for cycle: t1 -> t2 -> t1", {bin("tools/trace_view"), T + "/inv.log"});
    runQuiet({bin("bench/cond_lost_signal"), "--sched", "scripted", "--script", abs("bench/schedules/cond_lost_signal.sched"), "--quiet", "--log", T + "/ls.log", "--save", T + "/x/ls.sched"});
    expectOut("trace view on a lost signal names the condvar wait", "t1 holds \\{\\}, waits signal on c0", {bin("tools/trace_view"), T + "/ls.log"});
}

// ============================= DETERMINISM =============================
// the same program and choices, run 100 times, give byte-identical event logs: once for 100 runs of
// one random seed, once for 100 scripted replays of a recording

void determinism() {
    vector<string> progs = {"bench/lock_inversion_2", "tests/counter", "tests/trylock", "tests/spawn"};
    if (isExecutable(bin("bench/cond_lost_signal")))
        for (string p : {"bench/cond_lost_signal", "bench/producer_consumer", "bench/bank_transfer"}) progs.push_back(p);
    for (auto& p : progs) {
        string name = filesystem::path(p).filename().string();
        string exe = bin(p);
        runQuiet({exe, "--sched", "random", "--seed", "7", "--quiet", "--log", T + "/det_ref.log", "--save", T + "/det.sched"});
        string ref = readFile(T + "/det_ref.log");
        int same_seed = 0;
        int same_replay = 0;
        for (int i = 1; i <= 100; i++) {
            runQuiet({exe, "--sched", "random", "--seed", "7", "--quiet", "--log", T + "/det_run.log"});
            if (readFile(T + "/det_run.log") == ref) same_seed++;
            runQuiet({exe, "--sched", "scripted", "--script", T + "/det.sched", "--quiet", "--log", T + "/det_rep.log"});
            if (readFile(T + "/det_rep.log") == ref) same_replay++;
        }
        if (same_seed == 100) pass("determinism " + name + ": 100/100 identical logs (same seed)");
        else fail("determinism " + name, to_string(same_seed) + "/100 identical (same seed)");
        if (same_replay == 100) pass("determinism " + name + ": 100/100 identical logs (scripted replay)");
        else fail("determinism " + name, to_string(same_replay) + "/100 identical (replay)");
    }
}

// ============================= MAIN =============================

// run from the project root, then the requested sections in order
int main(int argc, char** argv) {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        filesystem::path root = filesystem::path(exe).parent_path().parent_path().parent_path();
        if (chdir(root.c_str()) != 0) return 12;
    }
    for (int i = 1; i < argc; i++) sections.push_back(argv[i]);
    T = envOr("IW_TMP", "/tmp/interweave_test_" + envOr("USER", "user"));
    makeDirs(T);
    root = filesystem::current_path().string();
    B = root + "/build";
    shim = B + "/libiwshim.so";
    child_cwd = T;    // stray files a run writes (such as <program>.deadlock.sched) go to the temp folder
    setvbuf(stdout, nullptr, _IOLBF, 0);

    if (want("step1")) step1();
    if (want("step2")) step2();
    if (want("step3")) step3();
    if (want("step4")) step4();
    if (want("step5")) step5();
    if (want("step6")) step6();
    if (want("step7")) step7();
    if (want("step8")) step8();
    if (want("step9")) step9();
    if (want("determinism")) determinism();

    printf("----\nfull suite: %d passed, %d failed\n", pass_count, fail_count);
    return fail_count == 0 ? 0 : 1;
}
