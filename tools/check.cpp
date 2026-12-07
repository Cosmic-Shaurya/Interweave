// ============================= CHECK =============================
// the one command: give it a C or C++ pthread program, get a deadlock verdict
// Usage: build/tools/check [--bounded [N] | --predict] <file.c|file.cpp>
//   (no flag)   try every distinct thread schedule (DPOR): exact answer
//   --bounded   try only schedules with at most N forced thread switches (default 2): cheaper, can miss
//   --predict   watch clean runs for conflicting lock orders: cheapest, only a guess

#include "analyze/fix.h"
#include "analyze/lockorder.h"
#include "tools/sh.h"

string prog;      // the compiled program
string dir;       // scratch files
string shim;      // the pthread shim library
string name;      // program name without extension

// run the compiled program under the shim with the given settings
Result runShim(const Env& extra) {
    Env env = {{"LD_PRELOAD", shim}, {"FAKEOS_OUT", dir}, {"FAKEOS_SAVE", dir + "/" + name + ".deadlock.sched"}};
    env.insert(env.end(), extra.begin(), extra.end());
    return run({prog}, env, true);
}

// replay a saved deadlock schedule and print who waits for what; true if it is a lock-order cycle
bool showDeadlock(const string& sched) {
    string log = dir + "/" + name + ".log";
    printf("Which threads wait for which locks:\n");
    Result r = runShim({{"FAKEOS_MODE", "replay"}, {"FAKEOS_SCRIPT", sched}, {"FAKEOS_LOG", log}});
    runShow({"./build/tools/trace_view", log});
    printf("\nReplayed the deadlock (exit code %d = deadlock). It happens the same way every time.\n", r.code);
    printf("Schedule saved at: %s\n", sched.c_str());
    return grepQ(r.out, "signature lock_cycle");
}

// lock-order graph from 20 runs that finished normally (one round-robin, the rest random)
LockGraph collectGraph(int& clean) {
    LockGraph g;
    clean = 0;
    string log = dir + "/" + name + ".predict.log";
    for (int r = 0; r < 20; r++) {
        Env env = {{"FAKEOS_MODE", "run"}, {"FAKEOS_SCHED", r == 0 ? "rr" : "random"}, {"FAKEOS_SEED", to_string(r)}, {"FAKEOS_LOG", log}};
        if (runShim(env).code == 0) {
            addLogToGraph(g, readFile(log));
            clean++;
        }
    }
    return g;
}

// print the suggested fixes for a lock-order graph
void printFix(const LockGraph& g) {
    FixSuggestion fx = suggestFix(g);
    if (!fx.lines.empty()) printf("Suggested fix:\n");
    for (auto& l : fx.lines) printf("  %s\n", l.c_str());
}

// after a found deadlock: suggest a fix if it is a lock-order cycle
void fixAfterDeadlock(bool lock_cycle) {
    if (!lock_cycle) {
        printf("\nNo automatic fix for this kind of deadlock (it is not a lock-order cycle).\n");
        return;
    }
    int clean = 0;
    LockGraph g = collectGraph(clean);
    if (clean == 0) {
        printf("\nNo fix suggested: every run got stuck, so there are no normal runs to learn the lock order from.\n");
        return;
    }
    printf("\n");
    printFix(g);
}

// one exploration under the shim; returns the summary line ("" if the program could not be explored)
string explore(const Env& extra, string& raw) {
    Env env = {{"FAKEOS_MODE", "explore"}};
    env.insert(env.end(), extra.begin(), extra.end());
    raw = runShim(env).out;
    vector<string> l = grepLines(raw, "^explore ");
    return l.empty() ? "" : l[0];
}

// default mode: every distinct schedule
int checkFull() {
    removeFiles(globSorted(dir, name + ".dpor.", ".sched"));
    string raw;
    string line = explore({}, raw);
    if (line.empty()) {
        printf("Could not explore the program. Output:\n%s\n", raw.substr(0, 600).c_str());
        return 12;
    }
    string execs = keyVal(line, "executions");
    string findings = keyVal(line, "findings");
    if (findings == "0" || findings.empty()) {
        if (keyVal(line, "complete", "[a-z]") == "yes") printf("\nNO DEADLOCK. Every distinct thread schedule was tried (%s runs).\n", execs.c_str());
        else printf("\nNo deadlock found in %s runs, but the search was cut short, so this is not a proof.\n", execs.c_str());
        return 0;
    }
    printf("\nDEADLOCK FOUND. %s distinct deadlock(s) in %s runs.\n", findings.c_str(), execs.c_str());
    if (keyVal(line, "complete", "[a-z]") != "yes") printf("The search hit its limit before finishing, so there may be more deadlocks than these.\n");
    fixAfterDeadlock(showDeadlock(dir + "/" + name + ".dpor.1.sched"));
    return 10;
}

// bounded mode: schedules with 0, 1, 2 ... N forced thread switches, stopping at the first deadlock
int checkBounded(int max_bound) {
    long total = 0;
    bool all_complete = true;
    for (int k = 0; k <= max_bound; k++) {
        removeFiles(globSorted(dir, name + ".", ".sched"));
        string raw;
        string line = explore({{"FAKEOS_ALGO", "brute"}, {"FAKEOS_BOUND", to_string(k)}}, raw);
        if (line.empty()) {
            printf("Could not explore the program. Output:\n%s\n", raw.substr(0, 600).c_str());
            return 12;
        }
        total += toNumber(keyVal(line, "executions"));
        if (keyVal(line, "complete", "[a-z]") != "yes") all_complete = false;
        string findings = keyVal(line, "findings");
        if (findings != "0" && !findings.empty()) {
            printf("\nDEADLOCK FOUND with only %d forced thread switch(es). %ld runs tried in total.\n", k, total);
            vector<string> path = sedP(raw, ".*schedule=([^ ]*).*", "\\1");
            fixAfterDeadlock(showDeadlock(path.empty() ? "" : path[0]));
            return 10;
        }
    }
    if (all_complete) printf("\nNo deadlock with up to %d forced thread switch(es). Every such schedule was tried (%ld runs).\n", max_bound, total);
    else printf("\nNo deadlock found in %ld runs, but the search was cut short.\n", total);
    printf("A deadlock that needs more switches is not ruled out. For the full answer run: check <file>\n");
    return 0;
}

// predict mode: lock orders seen in runs that finished normally
int checkPredict() {
    int clean = 0;
    LockGraph g = collectGraph(clean);
    if (clean == 0) {
        printf("\nEvery run got stuck or failed, so there is nothing to predict from. Run: check <file>\n");
        return 10;
    }
    vector<LockCycle> cycles = findCycles(g, parseFilters("threads,gate"));
    if (cycles.empty()) {
        printf("\nNo conflicting lock orders seen in %d runs that finished normally.\n", clean);
        printf("This is only a guess: prediction cannot see every kind of deadlock. For the exact answer run: check <file>\n");
        return 0;
    }
    printf("\nPOSSIBLE DEADLOCK predicted from %d runs that finished normally:\n", clean);
    for (auto& c : cycles) printf("  locks taken in conflicting order: %s   (thread:held>wanted@step %s)\n", cycleName(c).c_str(), cycleEdges(c).c_str());
    printFix(g);
    printf("This is a prediction, not proof. To confirm it, run: check <file>\n");
    return 10;
}

// run from the project root; compile, then run the chosen mode
int main(int argc, char** argv) {
    string mode = "full";
    int bound = 2;
    string file;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "--bounded") {
            mode = "bounded";
            if (i + 1 < argc && isdigit((unsigned char)argv[i + 1][0])) bound = atoi(argv[++i]);
        }
        else if (a == "--predict") mode = "predict";
        else if (file.empty()) file = a;
        else file = "";
    }
    if (file.empty()) {
        fprintf(stderr, "usage: check [--bounded [N] | --predict] <file.c|file.cpp>\n");
        return 12;
    }
    string src = filesystem::absolute(file).string();
    if (!exists(src)) {
        fprintf(stderr, "file not found: %s\n", file.c_str());
        return 12;
    }
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        filesystem::path root = filesystem::path(exe).parent_path().parent_path().parent_path();
        if (chdir(root.c_str()) != 0) return 12;
    }
    dir = envOr("IW_TMP", "/tmp/interweave_check_" + envOr("USER", "user"));
    makeDirs(dir);
    name = filesystem::path(src).stem().string();
    prog = dir + "/" + name;
    shim = filesystem::current_path().string() + "/build/libiwshim.so";
    setvbuf(stdout, nullptr, _IOLBF, 0);

    bool cpp = filesystem::path(src).extension() != ".c";
    Result c = run({cpp ? "g++" : "gcc", "-pthread", "-g", src, "-o", prog}, {}, true);
    if (c.code != 0) {
        printf("Could not compile %s:\n%s", file.c_str(), c.out.c_str());
        return 12;
    }
    printf("Checking %s (%s) ...\n", file.c_str(), mode == "full" ? "all schedules" : mode == "bounded" ? ("up to " + to_string(bound) + " forced switches").c_str() : "prediction");

    if (mode == "bounded") return checkBounded(bound);
    if (mode == "predict") return checkPredict();
    return checkFull();
}
