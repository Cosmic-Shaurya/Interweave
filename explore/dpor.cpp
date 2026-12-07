#include "explore/explorer.h"
#include "explore/dependence.h"

#include <algorithm>
#include <unordered_map>

// ============================= DPOR =============================
// dynamic partial-order reduction (Flanagan and Godefroid, POPL 2005), run after each execution.
// A vector clock per thread and per object gives the happens-before order of the run: executing
// step j by thread q on objects O merges every L[o] into C[q], increments C[q][q], stamps the
// step and writes C[q] back to every L[o]. Then for every state k and every live thread p with
// next op n(p): find the latest step i < k by another thread that is dependent with n(p), may be
// co-enabled with it, and does not happen before p's next op (checked against p's clock at k,
// i.e. before n(p) merges its own dependency). Steps i and n(p) are a race: their other order
// has not been covered, so a backtrack point is added at the state before step i.

typedef vector<int> Clock;

// componentwise max of b into a
static void mergeInto(Clock& a, const Clock& b) {
    if (a.size() < b.size()) a.resize(b.size(), 0);
    for (size_t i = 0; i < b.size(); i++) a[i] = max(a[i], b[i]);
}

// clock value for thread t (0 if the clock is shorter)
static int at(const Clock& c, int t) {
    return t < (int)c.size() ? c[t] : 0;
}

// race analysis after each execution: add backtrack points for every race in the current run
void Explorer::dporAnalyze(const vector<PendingOp>& final_ops) {
    // executed steps: frames with a chosen thread; the state after the last one is the final state
    int executed = 0;
    while (executed < (int)stack.size() && stack[executed].chosen >= 0) executed++;
    int from = analyzed_from;

    vector<PendingOp> step_op(executed);
    for (int k = 0; k < executed; k++) {
        for (const PendingOp& o : stack[k].ops) {
            if (o.tid == stack[k].chosen) step_op[k] = o;
        }
    }

    int threads = 1;
    for (const Frame& f : stack) {
        for (const PendingOp& o : f.ops) threads = max(threads, o.tid + 1);
    }
    for (const PendingOp& o : final_ops) threads = max(threads, o.tid + 1);

    vector<Clock> clock(threads, Clock(threads, 0));
    unordered_map<uint32_t, Clock> obj_clock;
    vector<int> stamp(executed, 0);         // C[q][q] of step k's thread right after step k

    for (int k = 0; k <= executed; k++) {
        // ---------------------------- RACES AT STATE k ----------------------------
        if (k >= from) {
            const vector<PendingOp>& live = k < (int)stack.size() ? stack[k].ops : final_ops;
            for (const PendingOp& p : live) {
                const Clock& cp = clock[p.tid];
                int race = -1;
                for (int i = k - 1; i >= 0; i--) {
                    const PendingOp& s = step_op[i];
                    if (s.tid == p.tid) continue;
                    if (!dependent(s, p) || !mayBeCoEnabled(s, p)) continue;
                    if (at(cp, s.tid) >= stamp[i]) continue;    // step i happens before p's next op
                    race = i;
                    break;
                }
                if (race < 0) continue;

                Frame& pre = stack[race];
                uint64_t want;
                if (pre.enabled & tidBit(p.tid)) {
                    want = tidBit(p.tid);
                }

                else {
                    // a thread of a later step that leads to p (happens before its next op)
                    want = 0;
                    for (int j = race + 1; j < k && !want; j++) {
                        int q = step_op[j].tid;
                        if ((pre.enabled & tidBit(q)) && at(cp, q) >= stamp[j]) want = tidBit(q);
                    }
                    if (!want) want = pre.enabled;      // conservative: every enabled thread
                }
                if (want != pre.enabled && (want & (pre.backtrack | pre.done))) continue;
                pre.backtrack |= want;
            }
        }
        if (k == executed) break;

        // ---------------------------- APPLY STEP k ----------------------------
        const PendingOp& s = step_op[k];
        Clock& cq = clock[s.tid];
        uint32_t keys[2];
        int n = opObjects(s.op, s.tid, keys);
        for (int i = 0; i < n; i++) {
            auto it = obj_clock.find(keys[i]);
            if (it != obj_clock.end()) mergeInto(cq, it->second);
        }
        cq[s.tid] += 1;
        stamp[k] = cq[s.tid];
        for (int i = 0; i < n; i++) obj_clock[keys[i]] = cq;
        if (s.op.kind == OP_SPAWN && s.op.obj < threads) clock[s.op.obj] = cq;   // child starts after the spawn
    }
}
