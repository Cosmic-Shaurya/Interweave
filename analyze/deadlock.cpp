#include "analyze/deadlock.h"

#include <algorithm>

// ============================= WAIT-FOR GRAPH =============================

// thread that t waits for in the wait-for graph (lock owner or join target), or -1
int waitTarget(const KernelState& st, const Tcb& t) {
    if (t.state != TS_LIVE) return -1;
    const Op& op = t.pending;
    if (op.kind == OP_LOCK) {
        int owner = st.mutexes[op.obj].owner;
        return owner;
    }
    if (op.kind == OP_JOIN) {
        if (st.isLive(op.obj)) return op.obj;
    }
    return -1;
}

// threads on a wait-for cycle reachable from tid (empty if none); a self-relock is a cycle of one
vector<int> cycleFrom(const KernelState& st, int tid) {
    vector<int> order;
    vector<int> seen_at(st.threads.size(), -1);
    int cur = tid;
    while (cur >= 0 && seen_at[cur] < 0) {
        seen_at[cur] = order.size();
        order.push_back(cur);
        if (!isEnabled(st, *st.threads[cur])) cur = waitTarget(st, *st.threads[cur]);
        else cur = -1;    // an enabled thread waits for nobody
    }
    if (cur < 0) return {};
    return vector<int>(order.begin() + seen_at[cur], order.end());
}

// ============================= CLASSIFICATION =============================

// object a blocked thread waits on, as "m1", "c0", "s2" or "t3"; "-" if not blocked
string waitedObject(const Tcb& t) {
    const Op& op = t.pending;
    switch (op.kind) {
        case OP_LOCK: return strf("m%d", op.obj);
        case OP_SEM_WAIT: return strf("s%d", op.obj);
        case OP_COND_WAIT: return strf("c%d", op.obj);
        case OP_JOIN: return strf("t%d", op.obj);
        default: return "-";
    }
}

// description of what a blocked thread is waiting for
static string waitDescription(const KernelState& st, const Tcb& t) {
    const Op& op = t.pending;
    if (op.kind == OP_LOCK) {
        int owner = st.mutexes[op.obj].owner;
        string what = op.phase == PHASE_RELOCK ? "re-LOCK" : "LOCK";
        if (owner == t.tid) return strf("%s m%d (already held by itself)", what.c_str(), op.obj);
        if (owner >= 0 && !st.isLive(owner)) return strf("%s m%d (owner t%d finished)", what.c_str(), op.obj, owner);
        return strf("%s m%d (owner t%d)", what.c_str(), op.obj, owner);
    }
    if (op.kind == OP_COND_WAIT) return strf("signal on c%d (released m%d)", op.obj, op.obj2);
    if (op.kind == OP_SEM_WAIT) return strf("SEM_WAIT s%d (count 0)", op.obj);
    if (op.kind == OP_JOIN) return strf("JOIN t%d", op.obj);
    return opName(op.kind);
}

// "m0+m2" or "-"
static string heldList(vector<int> held) {
    if (held.empty()) return "-";
    sort(held.begin(), held.end());
    string out;
    for (size_t i = 0; i < held.size(); i++) out += strf("%sm%d", i ? "+" : "", held[i]);
    return out;
}

// classify the state where no thread is enabled but some are unfinished
DeadlockInfo analyzeDeadlock(const KernelState& st) {
    DeadlockInfo d;
    for (Tcb* t : st.threads) {
        if (t->state != TS_LIVE) continue;
        StuckThread s;
        s.tid = t->tid;
        s.held = t->held;
        s.waits = waitedObject(*t);
        s.wait_desc = waitDescription(st, *t);
        s.last_op = t->last_op.empty() ? "(none)" : t->last_op;
        d.threads.push_back(s);
    }

    // priority 1: any wait-for cycle
    for (const StuckThread& s : d.threads) {
        d.cycle = cycleFrom(st, s.tid);
        if (!d.cycle.empty()) break;
    }

    bool any_cond = false, any_sem = false, nested = false;
    for (const StuckThread& s : d.threads) {
        const Op& op = st.threads[s.tid]->pending;
        if (op.kind == OP_COND_WAIT) {
            any_cond = true;
            // nested monitor: another stuck thread wants a lock this waiter still holds
            for (int h : s.held) {
                for (const StuckThread& o : d.threads) {
                    const Op& oop = st.threads[o.tid]->pending;
                    if (o.tid != s.tid && oop.kind == OP_LOCK && oop.obj == h) nested = true;
                }
            }
        }
        if (op.kind == OP_SEM_WAIT) any_sem = true;
    }

    if (!d.cycle.empty()) d.kind = "lock_cycle";
    else if (any_cond) {
        d.kind = "lost_signal";
        if (nested) d.subtype = "nested_monitor";
    }

    else if (any_sem) d.kind = "semaphore_deadlock";
    else d.kind = "stuck_other";

    for (StuckThread& s : d.threads) {
        s.in_cycle = find(d.cycle.begin(), d.cycle.end(), s.tid) != d.cycle.end();
    }

    d.signature = d.kind + (d.subtype.empty() ? "" : ":" + d.subtype);
    for (const StuckThread& s : d.threads) {
        d.signature += strf("|%d:%s:%s", s.tid, s.waits.c_str(), heldList(s.held).c_str());
    }
    return d;
}

// ============================= REPORT =============================

// human-readable report; the schedule path and replay command are added when given
string formatReport(const DeadlockInfo& d, int step, int cycle_step, const string& schedule_path,
                    const string& replay_cmd) {
    string kind = d.kind + (d.subtype.empty() ? "" : " (" + d.subtype + ")");
    string out = strf("DEADLOCK kind=%s at step %d", kind.c_str(), step);
    if (cycle_step >= 0) out += strf(", wait-for cycle formed at step %d", cycle_step);
    out += "\n";

    for (const StuckThread& s : d.threads) {
        out += strf("  t%-3d holds %-10s waits %-34s last %-22s in_cycle=%s\n", s.tid,
                    heldList(s.held).c_str(), s.wait_desc.c_str(), s.last_op.c_str(),
                    s.in_cycle ? "yes" : "no");
    }

    if (!d.cycle.empty()) {
        out += "  cycle:";
        for (int t : d.cycle) out += strf(" t%d ->", t);
        out += strf(" t%d\n", d.cycle[0]);
    }

    out += "signature " + d.signature + "\n";
    if (!schedule_path.empty()) out += "schedule " + schedule_path + "\n";
    if (!replay_cmd.empty()) out += "replay " + replay_cmd + "\n";
    return out;
}
