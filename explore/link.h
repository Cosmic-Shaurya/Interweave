#pragma once

#include "sched/scheduler.h"

// ============================= EXPLORER LINK =============================
// a pipe protocol between the explorer (parent, never has threads) and one execution (child).
//   child -> parent  'P' step n {tid, enabled, op}*n      one per scheduling point
//                    'E' code len finding n {..}*n        at the end, with the final live threads
//   parent -> child  int32 tid (or PICK_ABANDON)          only for steps past the replayed prefix
// Prefix steps are not answered: the child already has the prefix (inherited through fork).

// one live thread at a scheduling point, as sent over the pipe
struct OpRec {
    int32_t tid;
    uint8_t enabled;
    Op op;
};

// what the parent reads for one execution
struct ExecMessage {
    char type = 0;                  // 'P', 'E', or 0 if the child died without a message
    int step = 0;
    int code = 0;                   // 'E' only
    string finding;                 // 'E' only
    vector<OpRec> ops;
};

// child side: answers pick() from the prefix, then by asking the parent
class RemoteScheduler : public Scheduler {
public:
    RemoteScheduler(const vector<int>& prefix, int read_fd, int write_fd);

    void observe(const SchedPoint& point) override;
    int pick(int step, const vector<PendingOp>& enabled) override;
    void finished(int code, const string& finding, const SchedPoint& last) override;

private:
    vector<int> prefix;
    int rfd, wfd;
    string out;                     // buffered bytes for the parent

    void flush();
    void putPoint(const SchedPoint& point);
};

// parent side: read the next message from a child; false on EOF or a broken message
bool readMessage(int fd, ExecMessage& msg);

// parent side: send the chosen tid for the current step
bool sendChoice(int fd, int tid);

// wait for a forked child and translate its status to an exit code (signals become 12)
int waitChild(int pid);
