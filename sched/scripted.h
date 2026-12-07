#pragma once

#include "sched/scheduler.h"
#include "sched/schedule_file.h"

// ============================= SCRIPTED SCHEDULER =============================
// follows a list of tids; after the list it falls back to "keep running the current thread if
// enabled, else the lowest tid". A chosen tid that is not enabled, a pending op that differs from
// the recorded one, or a different final outcome is a divergence.

class ScriptedScheduler : public Scheduler {
public:
    explicit ScriptedScheduler(const ScheduleFile& schedule);

    int pick(int step, const vector<PendingOp>& enabled) override;
    string divergence(int steps, const string& finding) override;

private:
    ScheduleFile file;
    int current = -1;
    string why;                     // first mismatch, if any
};
