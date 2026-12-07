#include "sched/scripted.h"

// keep the schedule; nothing is checked until the run starts
ScriptedScheduler::ScriptedScheduler(const ScheduleFile& schedule) : file(schedule) {}

// the scripted tid while the list lasts, then the deterministic fallback
int ScriptedScheduler::pick(int step, const vector<PendingOp>& enabled) {
    if (step >= (int)file.choices.size()) {
        current = fallbackPick(current, enabled);
        return current;
    }

    int tid = file.choices[step];
    int idx = findTid(enabled, tid);
    if (idx < 0) {
        why = strf("step %d: schedule chooses t%d, which is not enabled", step, tid);
        return PICK_DIVERGE;
    }
    if (!file.ops.empty()) {
        string got = opString(tid, enabled[idx].op);
        if (got != file.ops[step]) {
            why = strf("step %d: schedule expects %s but t%d is at %s", step, file.ops[step].c_str(), tid, got.c_str());
            return PICK_DIVERGE;
        }
    }
    current = tid;
    return tid;
}

// first mismatch, or a run that ended early or with a different finding than recorded
string ScriptedScheduler::divergence(int steps, const string& finding) {
    if (!why.empty()) return why;
    if (finding.empty()) return "";
    if (steps < (int)file.choices.size()) {
        return strf("run ended (%s) at step %d but the schedule has %zu choices", finding.c_str(), steps, file.choices.size());
    }
    if (!file.finding.empty() && finding != file.finding) {
        return strf("run ended with '%s' but the schedule records '%s'", finding.c_str(), file.finding.c_str());
    }
    return "";
}
