#include "launcher/options.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

// usage text
string usageText(const string& program) {
    return
        "usage: " + program + " [options]\n"
        "run once:   --sched rr|random|scripted|pct|bounded|directed [--seed N] [--rand-seed N]\n"
        "            [--script file] [--log f] [--trace f] [--report f] [--save f] [--prog-arg s]\n"
        "            [--pct-depth d] [--pct-steps k] [--max-preemptions k] [--cycle spec] [--lockdep 0,1,2]\n"
        "            [--repeat N [--replay-check]] [--quiet] [--cpu N|-1]\n"
        "explore:    --explore [--mode brute|sleep|dpor|dpor+sleep] [--max-execs N] [--timeout s]\n"
        "            [--bound k] [--iterate-bounds] [--stop-first] [--out dir]\n"
        "            --crosscheck [--modes brute,sleep,dpor]    --fuzz N [--fuzz-seed s] [--fuzz-first i]\n"
        "            --trials N [--sched random|pct] [--trial-cap N]\n"
        "predict:    --predict [--runs N] [--filters threads,gate,lifetime|none] [--confirm] [--budget N]\n"
        "            [--suggest-fix]\n"
        "exit codes: 0 finished, 10 deadlock, 11 divergence, 12 internal error, 13 pruned, 14 check failed\n";
}

// strict integer parse; false if s is not a whole number
static bool toLong(const char* s, long& out) {
    char* end = nullptr;
    out = strtol(s, &end, 10);
    return end != s && *end == '\0';
}

// parse argv into opts; on error print a message and return false
bool parseOptions(int argc, char** argv, Options& opts) {
    opts.self_path = argv[0];
    const char* slash = strrchr(argv[0], '/');
    opts.program = slash ? slash + 1 : argv[0];

    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        bool has_value = i + 1 < argc;
        const char* v = has_value ? argv[i + 1] : "";
        long n = 0;

        // ---------------------------- FLAGS ----------------------------
        if (a == "--quiet") { opts.quiet = true; continue; }
        if (a == "--replay-check") { opts.replay_check = true; continue; }
        if (a == "--explore") { opts.explore = true; continue; }
        if (a == "--iterate-bounds") { opts.iterate_bounds = true; continue; }
        if (a == "--stop-first") { opts.stop_first = true; continue; }
        if (a == "--crosscheck") { opts.crosscheck = true; continue; }
        if (a == "--predict") { opts.predict = true; continue; }
        if (a == "--confirm") { opts.confirm = true; continue; }
        if (a == "--suggest-fix") { opts.suggest_fix = true; continue; }
        if (a == "--help" || a == "-h") {
            fputs(usageText(opts.program).c_str(), stdout);
            exit(0);
        }

        // ---------------------------- VALUES ----------------------------
        if (!has_value) {
            fprintf(stderr, "interweave: %s needs a value or is unknown\n%s", a.c_str(), usageText(opts.program).c_str());
            return false;
        }
        i++;
        bool num_ok = toLong(v, n);
        bool ok = true;
        if (a == "--sched") opts.sched = v;
        else if (a == "--script") opts.script = v;
        else if (a == "--log") opts.log_path = v;
        else if (a == "--trace") opts.trace_path = v;
        else if (a == "--report") opts.report_path = v;
        else if (a == "--save") opts.save_path = v;
        else if (a == "--prog-arg") { opts.prog_arg = v; opts.prog_arg_given = true; }
        else if (a == "--lockdep") opts.lockdep = v;
        else if (a == "--mode") opts.mode = v;
        else if (a == "--out") opts.out_dir = v;
        else if (a == "--modes") opts.crosscheck_modes = v;
        else if (a == "--filters") opts.filters = v;
        else if (a == "--cycle") opts.cycle_spec = v;
        else if (a == "--timeout") opts.timeout_s = atof(v);
        else if (a == "--seed") { ok = num_ok; opts.seed = n; }
        else if (a == "--cpu") { ok = num_ok && n >= -2; opts.cpu = n; }
        else if (a == "--rand-seed") { ok = num_ok; opts.rand_seed = n; opts.rand_seed_given = true; }
        else if (a == "--repeat") { ok = num_ok; opts.repeat = n; }
        else if (a == "--pct-depth") { ok = num_ok && n >= 1; opts.pct_depth = n; }
        else if (a == "--pct-steps") { ok = num_ok; opts.pct_steps = n; }
        else if (a == "--max-preemptions") { ok = num_ok; opts.max_preemptions = n; }
        else if (a == "--max-execs") { ok = num_ok; opts.max_execs = n; }
        else if (a == "--bound") { ok = num_ok; opts.bound = n; }
        else if (a == "--fuzz") { ok = num_ok; opts.fuzz = n; }
        else if (a == "--fuzz-seed") { ok = num_ok; opts.fuzz_seed = n; }
        else if (a == "--fuzz-first") { ok = num_ok && n >= 0; opts.fuzz_first = n; }
        else if (a == "--runs") { ok = num_ok; opts.predict_runs = n; }
        else if (a == "--budget") { ok = num_ok; opts.confirm_budget = n; }
        else if (a == "--trials") { ok = num_ok; opts.trials = n; opts.pct_trials = true; }
        else if (a == "--trial-cap") { ok = num_ok; opts.trial_cap = n; }
        else {
            fprintf(stderr, "interweave: unknown option %s\n%s", a.c_str(), usageText(opts.program).c_str());
            return false;
        }
        if (!ok) {
            fprintf(stderr, "interweave: bad value '%s' for %s\n", v, a.c_str());
            return false;
        }
    }
    return true;
}
