// ============================= SHIM DRIVER =============================
// runs before main() (constructor priority 101). The original process becomes the parent: it
// never creates threads, forks one child per execution and waits. Each child builds a kernel,
// adopts its main thread as thread 0 and returns from the constructor into the program's main()
// with its schedule configured; the child's exit code goes back to the parent.

#include "kernel/kernel.h"
#include "kernel/host.h"
#include "explore/explorer.h"
#include "explore/summary.h"
#include "sched/scripted.h"
#include "sched/advanced.h"
#include "launcher/options.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

// set by the shim wrappers' translation unit
void shimActivate();

// environment value or a default
static string env(const char* name, const char* def) {
    const char* v = getenv(name);
    return v && *v ? v : def;
}

// basename of the running executable
static string programName() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return "program";
    buf[n] = '\0';
    const char* slash = strrchr(buf, '/');
    return slash ? slash + 1 : buf;
}

// absolute path of the running executable and of this shim library, for replay commands
static string selfPaths(string& shim_path) {
    Dl_info info;
    shim_path = dladdr((void*)&programName, &info) && info.dli_fname ? info.dli_fname : "libiwshim.so";
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return "./program";
    buf[n] = '\0';
    return buf;
}

// wait for a child and translate its status to an exit code
static int waitFor(int pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return EXIT_INTERNAL;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return EXIT_INTERNAL;
}

// main returned (exit): the execution ends here; writes the outputs and leaves with the run's code
static void onMainExit() {
    if (g_kernel && g_kernel->onProgramThread()) g_kernel->finishFromMainExit();
}

// turn this (child) process into one execution and return into main()
static void becomeExecution(Scheduler* s, const KernelConfig& cfg) {
    initHost();
    alarm(120);
    g_kernel = new Kernel(s, cfg);
    atexit(onMainExit);
    g_kernel->adoptCallerAsMain();
    shimActivate();
}

// kernel settings for a run or replay from the environment
static KernelConfig configFromEnv(bool record) {
    string shim_path;
    string exe = selfPaths(shim_path);
    KernelConfig cfg;
    cfg.program = programName();
    cfg.record = record;
    cfg.quiet = !record;
    cfg.rand_seed = strtoull(env("FAKEOS_RAND_SEED", "0").c_str(), nullptr, 10);
    cfg.log_path = env("FAKEOS_LOG", "");
    cfg.trace_path = env("FAKEOS_TRACE", "");
    cfg.report_path = env("FAKEOS_REPORT", "");
    cfg.save_path = env("FAKEOS_SAVE", "");
    cfg.replay_prefix = "FAKEOS_MODE=replay FAKEOS_SCRIPT=";
    cfg.replay_suffix = " LD_PRELOAD=" + shim_path + " " + exe;
    return cfg;
}

// run (or replay) one execution in a forked child; the parent leaves with the child's code
static void runOnce(const string& mode) {
    fflush(stdout);
    int pid = fork();
    if (pid < 0) dieWith(EXIT_INTERNAL, "fork failed");
    if (pid > 0) _exit(waitFor(pid));

    KernelConfig cfg = configFromEnv(true);
    Scheduler* s = nullptr;
    if (mode == "replay") {
        ScheduleFile file;
        string err;
        if (!loadSchedule(env("FAKEOS_SCRIPT", ""), file, err)) dieWith(EXIT_INTERNAL, err);
        cfg.rand_seed = file.seed;
        s = new ScriptedScheduler(file);
    }

    else {
        Options o;
        o.sched = env("FAKEOS_SCHED", "rr");
        o.pct_depth = atoi(env("FAKEOS_PCT_DEPTH", "2").c_str());
        o.max_preemptions = atoi(env("FAKEOS_MAX_PREEMPTIONS", "0").c_str());
        uint64_t seed = strtoull(env("FAKEOS_SEED", "0").c_str(), nullptr, 10);
        if (o.sched == "rr") s = new RoundRobinScheduler();
        else if (o.sched == "random") s = new RandomScheduler(seed);
        else {
            string err;
            s = makeAdvancedScheduler(o, seed, err);
            if (!s) dieWith(EXIT_INTERNAL, err);
        }
    }
    becomeExecution(s, cfg);
}

// explore: one forked child per execution, the search in this (parent) process
static void explore() {
    string shim_path;
    string exe = selfPaths(shim_path);
    ExploreConfig ec;
    ec.mode = env("FAKEOS_ALGO", "dpor");
    ec.program = programName();
    ec.out_dir = env("FAKEOS_OUT", ".");
    ec.bound = atoi(env("FAKEOS_BOUND", "-1").c_str());
    ec.max_execs = atol(env("FAKEOS_MAX_EXECS", "200000").c_str());
    ec.timeout_s = atof(env("FAKEOS_TIMEOUT", "600").c_str());
    mkdir(ec.out_dir.c_str(), 0755);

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
            int devnull = open("/dev/null", O_WRONLY);
            dup2(devnull, 1);       // the program's own output would repeat once per execution
            close(devnull);
            becomeExecution(new RemoteScheduler(prefix, to_child[0], from_child[1]), configFromEnv(false));
            return;                 // into main()
        }
        close(to_child[0]);
        close(from_child[1]);
        ex.runExecution(pid, from_child[0], to_child[1]);
    }

    const ExploreStats& s = ex.stats();
    printExploration(ec.program, "FAKEOS_MODE=replay FAKEOS_SCRIPT=", " LD_PRELOAD=" + shim_path + " " + exe, ec, s);
    fflush(stdout);
    if (!s.error.empty()) _exit(EXIT_INTERNAL);
    _exit(s.findings.empty() ? EXIT_FINISHED : EXIT_DEADLOCK);
}

// entry point: decide the mode before the program's main() runs
__attribute__((constructor(101))) static void shimInit() {
    string mode = env("FAKEOS_MODE", "");
    if (mode.empty()) return;
    initHost();
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(sched_getcpu() < 0 ? 0 : sched_getcpu(), &set);
    sched_setaffinity(0, sizeof(set), &set);
    unsetenv("LD_PRELOAD");         // programs the demo might exec are not under the kernel
    if (mode == "explore") explore();
    else if (mode == "run" || mode == "replay") runOnce(mode);
    else dieWith(EXIT_INTERNAL, "FAKEOS_MODE must be run, explore or replay");
}
