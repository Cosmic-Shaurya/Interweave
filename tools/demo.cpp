// ============================= DEMO =============================
// end-to-end demo: normal run, found deadlock, replay, trace view, prediction, verified fix
// Usage: build/tools/demo

#include "tools/sh.h"

// print a step heading
void step(const string& text) {
    printf("\n=== %s ===\n", text.c_str());
}

// run from the project root, then walk through the six steps
int main() {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        filesystem::path root = filesystem::path(exe).parent_path().parent_path().parent_path();
        if (chdir(root.c_str()) != 0) return 12;
    }
    string d = envOr("IW_TMP", "/tmp/interweave_demo_" + envOr("USER", "user"));
    makeDirs(d);
    string shim = filesystem::current_path().string() + "/build/libiwshim.so";
    setvbuf(stdout, nullptr, _IOLBF, 0);

    step("1. an unmodified pthread program, run normally (usually fine)");
    runShow({"./build/demo/inversion"});

    step("2. the same binary under the shim: DPOR explores its schedules");
    runShow({"./build/demo/inversion"}, {{"FAKEOS_MODE", "explore"}, {"FAKEOS_OUT", d}, {"LD_PRELOAD", shim}});
    string s = d + "/inversion.dpor.1.sched";

    step("3. replay the found schedule (exit code 10 = deadlock), with an event log");
    int code = runShow({"./build/demo/inversion"}, {{"FAKEOS_MODE", "replay"}, {"FAKEOS_SCRIPT", s}, {"FAKEOS_LOG", d + "/inversion.log"}, {"FAKEOS_SAVE", d + "/inversion.deadlock.sched"}, {"LD_PRELOAD", shim}});
    printf("exit code %d\n", code);

    step("4. per-thread timeline of the deadlock");
    runShow({"./build/tools/trace_view", d + "/inversion.log"});

    step("5. prediction from clean runs of the native benchmark, confirmed by the directed scheduler");
    runShow({"./build/bench/lock_inversion_2", "--predict", "--confirm", "--suggest-fix", "--out", d});

    step("6. the suggested fix (iw_lock_all), verified by complete DPOR exploration and prediction");
    runShow({"./build/bench/lock_inversion_2_fixed", "--explore", "--mode", "dpor", "--out", d});
    runShow({"./build/bench/lock_inversion_2_fixed", "--predict", "--filters", "none", "--out", d});
    return 0;
}
