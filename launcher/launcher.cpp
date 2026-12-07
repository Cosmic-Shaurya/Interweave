#include "launcher/launcher.h"
#include "kernel/kernel.h"
#include "kernel/event_log.h"
#include "sched/scripted.h"
#include "sched/advanced.h"

#include <cerrno>
#include <sched.h>
#include <cstdio>
#include <dirent.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

// ============================= CHILD =============================

// host body of thread 0: the program's own main thread
static void mainTrampoline(void*) {
    iw_main();
}

// build the scheduler named by opts.sched; script is used by scripted replay
Scheduler* makeScheduler(const Options& opts, uint64_t seed, const ScheduleFile* script, string& err) {
    if (opts.sched == "rr") return new RoundRobinScheduler();
    if (opts.sched == "random") return new RandomScheduler(seed);
    if (opts.sched == "scripted") {
        if (!script) {
            err = "--sched scripted needs --script file";
            return nullptr;
        }
        return new ScriptedScheduler(*script);
    }
    return makeAdvancedScheduler(opts, seed, err);
}

// kernel configuration for one execution from the launcher options
KernelConfig kernelConfigFrom(const Options& opts, bool record) {
    KernelConfig cfg;
    cfg.program = opts.program;
    cfg.prog_arg = opts.prog_arg;
    cfg.rand_seed = opts.rand_seed;
    cfg.record = record;
    cfg.quiet = opts.quiet;
    cfg.log_path = opts.log_path;
    cfg.trace_path = opts.trace_path;
    cfg.report_path = opts.report_path;
    cfg.save_path = opts.save_path;
    cfg.replay_prefix = opts.self_path + " --sched scripted --script ";
    cfg.lockdep_order = opts.lockdep;
    return cfg;
}

// run the program once in this (child) process under scheduler s; never returns
void runChildWith(const KernelConfig& cfg, Scheduler* s) {
    alarm(120);     // a hung execution is a kernel bug: the watchdog turns it into exit 12
    g_kernel = new Kernel(s, cfg);
    g_kernel->runMain(mainTrampoline, nullptr);
}

// run the program once in this (child) process; never returns
[[noreturn]] static void runChild(const Options& opts, uint64_t seed, bool record) {
    KernelConfig cfg = kernelConfigFrom(opts, record);
    ScheduleFile script;
    bool have_script = false;
    if (opts.sched == "scripted") {
        string err;
        if (opts.script.empty()) dieWith(EXIT_INTERNAL, "--sched scripted needs --script file");
        if (!loadSchedule(opts.script, script, err)) dieWith(EXIT_INTERNAL, err);
        have_script = true;
        // the recorded data seed and program argument are part of the schedule
        if (!opts.rand_seed_given) cfg.rand_seed = script.seed;
        if (!opts.prog_arg_given) cfg.prog_arg = script.prog_arg;
    }

    string err;
    Scheduler* s = makeScheduler(opts, seed, have_script ? &script : nullptr, err);
    if (!s) dieWith(EXIT_INTERNAL, err);
    runChildWith(cfg, s);
}

// ============================= PARENT =============================

// abort if the calling process has more than one thread (fork would be unsafe)
void requireSingleThreaded() {
    DIR* d = opendir("/proc/self/task");
    if (!d) return;
    int n = 0;
    while (struct dirent* e = readdir(d)) {
        if (e->d_name[0] != '.') n++;
    }
    closedir(d);
    if (n > 1) dieWith(EXIT_INTERNAL, strf("launcher process has %d threads; fork would be unsafe", n));
}

// fork one child that runs the program once under opts with this scheduler seed; return its exit code
int runOnceForked(const Options& opts, uint64_t seed, bool record) {
    fflush(stdout);
    fflush(stderr);
    int pid = fork();
    if (pid < 0) dieWith(EXIT_INTERNAL, "fork failed");
    if (pid == 0) runChild(opts, seed, record);
    return waitChild(pid);
}

// run seeds seed .. seed+repeat-1 without recording and print one tally line
static int repeatMain(const Options& opts) {
    int counts[16] = {0};
    long first[16];
    for (long& f : first) f = -1;
    for (int i = 0; i < opts.repeat; i++) {
        uint64_t seed = opts.seed + i;
        int code = runOnceForked(opts, seed, false);
        int slot = code < 16 ? code : 15;
        counts[slot]++;
        if (first[slot] < 0) first[slot] = seed;
    }
    printf("repeat program=%s sched=%s runs=%d finished=%d deadlock=%d divergence=%d error=%d pruned=%d check=%d",
           opts.program.c_str(), opts.sched.c_str(), opts.repeat, counts[EXIT_FINISHED], counts[EXIT_DEADLOCK],
           counts[EXIT_DIVERGENCE], counts[EXIT_INTERNAL], counts[EXIT_PRUNED], counts[EXIT_CHECK]);
    if (first[EXIT_DEADLOCK] >= 0) printf(" first_deadlock_seed=%ld", first[EXIT_DEADLOCK]);
    if (first[EXIT_CHECK] >= 0) printf(" first_check_seed=%ld", first[EXIT_CHECK]);
    printf("\n");
    return counts[EXIT_INTERNAL] || counts[EXIT_DIVERGENCE] ? EXIT_INTERNAL : 0;
}

// with --repeat: record each seed's run, replay it with the scripted scheduler, compare the logs
static int replayCheckMain(const Options& opts) {
    string base = strf("%s/.replaycheck_%d", opts.out_dir.c_str(), (int)getpid());
    string rec_log = base + ".rec.log", rec_sched = base + ".sched", rep_log = base + ".rep.log";
    int identical = 0, divergent = 0, mismatched = 0, errors = 0;
    long first_bad = -1;

    for (int i = 0; i < opts.repeat; i++) {
        uint64_t seed = opts.seed + i;
        Options rec = opts;
        rec.quiet = true;
        rec.log_path = rec_log;
        rec.save_path = rec_sched;
        rec.trace_path = rec.report_path = "";
        int code_rec = runOnceForked(rec, seed, true);

        Options rep = rec;
        rep.sched = "scripted";
        rep.script = rec_sched;
        rep.log_path = rep_log;
        rep.save_path = base + ".rep.sched";
        int code_rep = runOnceForked(rep, seed, true);

        string a, b;
        bool same = readTextFile(rec_log, a) && readTextFile(rep_log, b) && a == b;
        if (code_rec == EXIT_INTERNAL || code_rep == EXIT_INTERNAL) errors++;
        else if (code_rep == EXIT_DIVERGENCE) divergent++;
        else if (!same || code_rec != code_rep) mismatched++;
        else identical++;
        if (identical != i + 1 && first_bad < 0) first_bad = seed;
    }
    for (const string& f : {rec_log, rec_sched, rep_log, base + ".rep.sched"}) unlink(f.c_str());

    printf("replaycheck program=%s sched=%s runs=%d identical=%d divergence=%d mismatched=%d error=%d",
           opts.program.c_str(), opts.sched.c_str(), opts.repeat, identical, divergent, mismatched, errors);
    if (first_bad >= 0) printf(" first_bad_seed=%ld", first_bad);
    printf("\n");
    return identical == opts.repeat ? 0 : EXIT_DIVERGENCE;
}

// run this process and every child on one CPU: only one thread runs at a time anyway, and the
// baton hand-offs are several times faster without cross-CPU wake-ups
static void pinToCpu(int cpu) {
    if (cpu == -1) return;
    if (cpu == -2) cpu = sched_getcpu();
    if (cpu < 0) return;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    sched_setaffinity(0, sizeof(set), &set);
}

// entry point of every program binary (called from main)
int launcherMain(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    Options opts;
    if (!parseOptions(argc, argv, opts)) return EXIT_INTERNAL;
    requireSingleThreaded();
    pinToCpu(opts.cpu);

    if (opts.explore || opts.crosscheck || opts.iterate_bounds || opts.fuzz > 0) return exploreMain(opts);
    if (opts.predict) return predictMain(opts);
    if (opts.pct_trials) return trialsMain(opts);
    if (opts.repeat > 0 && opts.replay_check) return replayCheckMain(opts);
    if (opts.repeat > 0) return repeatMain(opts);
    return runOnceForked(opts, opts.seed, true);
}
