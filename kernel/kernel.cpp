#include "kernel/kernel.h"
#include "kernel/host.h"
#include "analyze/deadlock.h"
#include "sched/schedule_file.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

Kernel* g_kernel = nullptr;
static thread_local Tcb* t_self = nullptr;     // this host thread's control block, if a program thread

// ============================= ENABLED PREDICATES =============================

// the pending op of t can execute now (blocking is modelled as "not enabled")
bool isEnabled(const KernelState& st, const Tcb& t) {
    if (t.state != TS_LIVE) return false;
    const Op& op = t.pending;
    switch (op.kind) {
        case OP_LOCK: return st.mutexes[op.obj].isFree();
        case OP_SEM_WAIT: return st.sems[op.obj].count > 0;
        case OP_JOIN: return !st.isLive(op.obj);
        case OP_COND_WAIT: return op.phase != PHASE_COND_SLEEP;
        default: return true;       // TRYLOCK, UNLOCK, POST, SIGNAL, YIELD, RAND, TIME, EXIT, *_INIT, SPAWN
    }
}

// ============================= CONSTRUCTION =============================

// set up the hand-off primitives; the kernel starts empty
Kernel::Kernel(Scheduler* scheduler, const KernelConfig& config) : sched(scheduler), cfg(config) {
    initHost();
    host.mutex_init(&mu, nullptr);
    host.cond_init(&kernel_cv, nullptr);

    // lockdep order "2,0,1" gives m2 rank 0, m0 rank 1, m1 rank 2
    if (!cfg.lockdep_order.empty()) {
        string cur;
        int rank = 0;
        string order = cfg.lockdep_order + ",";
        for (char ch : order) {
            if (ch != ',') {
                cur += ch;
                continue;
            }
            if (cur.empty()) continue;
            int m = atoi(cur[0] == 'm' ? cur.c_str() + 1 : cur.c_str());
            if ((int)lockdep_rank.size() <= m) lockdep_rank.resize(m + 1, -1);
            lockdep_rank[m] = rank++;
            cur.clear();
        }
    }
}

// ============================= HAND-OFF =============================

// host entry point of every program thread
static void* threadEntry(void* p) {
    Tcb* t = (Tcb*)p;
    t_self = t;
    t->fn(t->arg);
    g_kernel->syscall(makeOp(OP_EXIT));     // never returns: finished threads are never woken
    return nullptr;
}

// allocate a control block with the next tid (no host thread yet)
Tcb* Kernel::newThread(iw_thread_fn fn, void* arg) {
    Tcb* t = new Tcb();
    t->tid = st.threads.size();
    t->fn = fn;
    t->arg = arg;
    t->rng = cfg.rand_seed * 0x100000001B3ull + 0x9E3779B97F4A7C15ull * (uint64_t)(t->tid + 1);
    host.cond_init(&t->wake_cv, nullptr);
    st.threads.push_back(t);
    return t;
}

// start t's host thread and wait until it stops at its first syscall
void Kernel::launchThread(Tcb* t) {
    if (host.create(&t->host_thread, nullptr, threadEntry, t) != 0) {
        programError(strf("cannot create host thread for t%d", t->tid));
    }
    host.detach(t->host_thread);
    waitTurn();
}

// called with mu held: sleep until the running program thread hands the baton back
void Kernel::waitTurn() {
    while (!kernel_turn) host.cond_wait(&kernel_cv, &mu);
    kernel_turn = false;
}

// hand the baton to t with its syscall result, then wait for its next syscall
void Kernel::wake(Tcb* t, long result) {
    t->result = result;
    t->go = true;
    host.cond_signal(&t->wake_cv);
    waitTurn();
}

// called by a program thread: stop at op, wait for the kernel to execute it, return its result
long Kernel::syscall(const Op& op, iw_thread_fn fn, void* arg) {
    Tcb* self = t_self;
    if (!self) dieWith(EXIT_INTERNAL, "iw_* call from a thread the kernel does not know");

    host.mutex_lock(&mu);
    self->pending = op;
    self->spawn_fn = fn;
    self->spawn_arg = arg;
    self->blocked_logged = false;
    kernel_turn = true;
    host.cond_signal(&kernel_cv);
    while (!self->go) host.cond_wait(&self->wake_cv, &mu);
    self->go = false;
    long r = self->result;
    host.mutex_unlock(&mu);
    return r;
}

// the calling host thread is a program thread of this kernel
bool Kernel::onProgramThread() const {
    return t_self != nullptr;
}

// tid of the calling program thread (-1 if it is not one)
int Kernel::currentTid() const {
    return t_self ? t_self->tid : -1;
}

// start thread 0 running fn(arg) on a new host thread and run the scheduling loop on this one
void Kernel::runMain(iw_thread_fn fn, void* arg) {
    host.mutex_lock(&mu);
    Tcb* t0 = newThread(fn, arg);
    launchThread(t0);
    loop();
}

// shim kernel thread: wait for thread 0's first syscall, then schedule forever
static void* shimLoopEntry(void* p);

// shim mode: make the calling host thread thread 0 and run the loop on a new host thread
void Kernel::adoptCallerAsMain() {
    host.mutex_lock(&mu);
    Tcb* t0 = newThread(nullptr, nullptr);
    t_self = t0;
    pthread_t loop_thread;
    if (host.create(&loop_thread, nullptr, shimLoopEntry, this) != 0) {
        dieWith(EXIT_INTERNAL, "cannot create the kernel thread");
    }
    host.detach(loop_thread);
    host.mutex_unlock(&mu);
}

// gives the shim thread entry access to the private loop
struct KernelLoopAccess {
    // lock, wait for thread 0's first syscall, run the loop
    static void run(Kernel* k) {
        host.mutex_lock(&k->mu);
        k->waitTurn();
        k->loop();
    }
};

// shim kernel thread: wait for thread 0's first syscall, then schedule forever
static void* shimLoopEntry(void* p) {
    KernelLoopAccess::run((Kernel*)p);
    return nullptr;
}

// ============================= SCHEDULING =============================

// fill the id a creating op would get if it ran now (deterministic for a given state)
void Kernel::fillCreationIds(Op& op) const {
    if (op.kind == OP_SPAWN) op.obj = st.threads.size();
    else if (op.kind == OP_MUTEX_INIT) op.obj = st.mutexes.size();
    else if (op.kind == OP_SEM_INIT) op.obj = st.sems.size();
    else if (op.kind == OP_COND_INIT) op.obj = st.conds.size();
}

// reject a pending op that names an object that does not exist
static string invalidObject(const KernelState& st, const Tcb& t) {
    const Op& op = t.pending;
    int nm = st.mutexes.size(), ns = st.sems.size(), nc = st.conds.size(), nt = st.threads.size();
    switch (op.kind) {
        case OP_LOCK:
        case OP_TRYLOCK:
        case OP_UNLOCK:
            if (op.obj < 0 || op.obj >= nm) return strf("t%d: %s of unknown mutex %d", t.tid, opName(op.kind), op.obj);
            break;
        case OP_SEM_WAIT:
        case OP_SEM_POST:
            if (op.obj < 0 || op.obj >= ns) return strf("t%d: %s of unknown semaphore %d", t.tid, opName(op.kind), op.obj);
            break;
        case OP_COND_SIGNAL:
        case OP_COND_BROADCAST:
            if (op.obj < 0 || op.obj >= nc) return strf("t%d: %s of unknown condvar %d", t.tid, opName(op.kind), op.obj);
            break;
        case OP_COND_WAIT:
            if (op.obj < 0 || op.obj >= nc) return strf("t%d: COND_WAIT on unknown condvar %d", t.tid, op.obj);
            if (op.obj2 < 0 || op.obj2 >= nm) return strf("t%d: COND_WAIT with unknown mutex %d", t.tid, op.obj2);
            break;
        case OP_JOIN:
            if (op.obj < 0 || op.obj >= nt) return strf("t%d: JOIN of unknown thread %d", t.tid, op.obj);
            break;
        default:
            break;
    }
    return "";
}

// collect every live thread's pending op and enabled flag; log newly blocked ops
SchedPoint Kernel::buildPoint() {
    SchedPoint p;
    p.step = st.step;
    for (Tcb* t : st.threads) {
        if (t->state != TS_LIVE) continue;
        fillCreationIds(t->pending);
        string bad = invalidObject(st, *t);
        if (!bad.empty()) programError(bad);

        bool en = isEnabled(st, *t);
        p.ops.push_back({t->tid, t->pending});
        p.enabled.push_back(en);

        if (!en && !t->blocked_logged) {
            t->blocked_logged = true;
            if (cfg.record) log.add(st.step, t->tid, opName(t->pending.kind), opObject(t->pending), "blocked");
            // a cycle can only close at the edge this thread just added
            if (cycle_step < 0 && !cycleFrom(st, t->tid).empty()) cycle_step = st.step;
        }
    }
    return p;
}

// run the scheduler until the program finishes, deadlocks or the run is abandoned
void Kernel::loop() {
    for (;;) {
        SchedPoint point = buildPoint();
        if (point.ops.empty()) finishRun(EXIT_FINISHED, "finished", point, "");

        vector<PendingOp> enabled;
        for (size_t i = 0; i < point.ops.size(); i++) {
            if (point.enabled[i]) enabled.push_back(point.ops[i]);
        }
        if (enabled.empty()) finishDeadlock(point);

        sched->observe(point);
        int tid = sched->pick(st.step, enabled);
        if (tid == PICK_ABANDON) finishRun(EXIT_PRUNED, "pruned", point, "");
        if (tid == PICK_DIVERGE || findTid(enabled, tid) < 0) {
            string why = sched->divergence(st.step, "");
            if (why.empty()) why = strf("step %d: scheduler chose t%d, which is not enabled", st.step, tid);
            finishRun(EXIT_DIVERGENCE, "divergence", point, why);
        }

        Tcb* t = st.threads[tid];
        Op op = t->pending;
        if (cfg.record) {
            trace += strf("%d\t%d\t", st.step, tid);
            for (size_t i = 0; i < point.ops.size(); i++) {
                trace += (i ? " " : "") + opString(point.ops[i].tid, point.ops[i].op) + (point.enabled[i] ? ":e" : ":d");
            }
            trace += "\n";
            chosen_ops.push_back(opString(tid, op));
        }
        choices.push_back(tid);

        long result = 0;
        string text;
        bool resume = execute(t, result, text);
        t->local_steps++;
        if (cfg.record) {
            log.add(st.step, tid, opName(op.kind), opObject(op), text);
            t->last_op = strf("%s %s %s", opName(op.kind), opObject(op).c_str(), text.c_str());
        }
        sched->executed(st.step, tid, op, result);
        st.step++;
        if (resume) wake(t, result);
    }
}

// apply t's pending op to the kernel state; false if t stays parked (EXIT, cond sleep)
bool Kernel::execute(Tcb* t, long& result, string& text) {
    Op& op = t->pending;
    text = "ok";
    switch (op.kind) {
        case OP_SPAWN: {
            Tcb* child = newThread(t->spawn_fn, t->spawn_arg);
            launchThread(child);
            result = child->tid;
            return true;
        }
        case OP_JOIN:
            return true;
        case OP_LOCK: {
            checkLockdep(t, op.obj);
            st.mutexes[op.obj].owner = t->tid;
            t->held.push_back(op.obj);
            if (op.phase == PHASE_RELOCK) text = "reacquired";
            return true;
        }
        case OP_TRYLOCK: {
            MutexObj& m = st.mutexes[op.obj];
            if (m.isFree()) {
                m.owner = t->tid;
                t->held.push_back(op.obj);
                result = 1;
            }

            else {
                result = 0;
                text = "busy";
            }
            return true;
        }
        case OP_UNLOCK: {
            checkMutex(op.obj, "UNLOCK");
            if (st.mutexes[op.obj].owner != t->tid) {
                programError(strf("t%d: UNLOCK of m%d, which it does not hold", t->tid, op.obj));
            }
            st.mutexes[op.obj].owner = -1;
            t->held.erase(find(t->held.begin(), t->held.end(), op.obj));
            return true;
        }
        case OP_MUTEX_INIT:
            st.mutexes.push_back(MutexObj());
            result = st.mutexes.size() - 1;
            return true;
        case OP_SEM_INIT: {
            if (op.arg < 0) programError(strf("t%d: SEM_INIT with negative count %d", t->tid, op.arg));
            SemObj s;
            s.count = op.arg;
            st.sems.push_back(s);
            result = st.sems.size() - 1;
            text = strf("count=%d", op.arg);
            return true;
        }
        case OP_SEM_WAIT:
            st.sems[op.obj].count--;
            return true;
        case OP_SEM_POST:
            st.sems[op.obj].count++;
            return true;
        case OP_COND_INIT:
            st.conds.push_back(CondObj());
            result = st.conds.size() - 1;
            return true;
        case OP_COND_WAIT: {
            // atomically release the mutex and join the condvar queue
            if (st.mutexes[op.obj2].owner != t->tid) {
                programError(strf("t%d: COND_WAIT on c%d without holding m%d", t->tid, op.obj, op.obj2));
            }
            st.mutexes[op.obj2].owner = -1;
            t->held.erase(find(t->held.begin(), t->held.end(), op.obj2));
            st.conds[op.obj].waiters.push_back(t->tid);
            op.phase = PHASE_COND_SLEEP;
            t->blocked_logged = false;
            text = "wait";
            return false;
        }
        case OP_COND_SIGNAL:
        case OP_COND_BROADCAST: {
            CondObj& c = st.conds[op.obj];
            text = "";
            while (!c.waiters.empty()) {
                Tcb* w = st.threads[c.waiters.front()];
                c.waiters.pop_front();
                // the waiter's pending op becomes an internal re-LOCK of its mutex
                Op relock = makeOp(OP_LOCK, w->pending.obj2);
                relock.phase = PHASE_RELOCK;
                w->pending = relock;
                w->blocked_logged = false;
                text += strf("%st%d", text.empty() ? "" : ",", w->tid);
                if (op.kind == OP_COND_SIGNAL) break;
            }
            if (text.empty()) text = "none";
            return true;
        }
        case OP_YIELD:
            return true;
        case OP_RAND:
            result = randBelow(t->rng, (uint32_t)op.arg);
            text = strf("%ld", result);
            return true;
        case OP_TIME:
            result = (long)t->local_steps;
            text = strf("%ld", result);
            return true;
        case OP_EXIT:
            t->state = TS_FINISHED;
            return false;
        default:
            programError(strf("t%d: unknown op %d", t->tid, op.kind));
    }
}

// ============================= CHECKS =============================

// mutex id must exist
void Kernel::checkMutex(int m, const char* what) {
    if (m < 0 || m >= (int)st.mutexes.size()) programError(strf("%s of unknown mutex %d", what, m));
}

// lockdep mode: report an acquisition of m while holding a mutex ranked after it
void Kernel::checkLockdep(Tcb* t, int m) {
    if (lockdep_rank.empty()) return;
    int rm = m < (int)lockdep_rank.size() ? lockdep_rank[m] : -1;
    if (rm < 0) return;
    for (int h : t->held) {
        int rh = h < (int)lockdep_rank.size() ? lockdep_rank[h] : -1;
        if (rh > rm) {
            lockdep_report += strf("lockdep: step %d t%d takes m%d (rank %d) while holding m%d (rank %d)\n",
                                   st.step, t->tid, m, rm, h, rh);
        }
    }
}

// the program misused the API: end the run as an internal error
void Kernel::programError(const string& msg) {
    SchedPoint none;
    finishRun(EXIT_INTERNAL, "error", none, "program error: " + msg);
}

// called by a program thread holding the baton: end the execution with code and message
void Kernel::failFromThread(int code, const string& msg) {
    host.mutex_lock(&mu);
    SchedPoint none;
    none.step = st.step;
    finishRun(code, code == EXIT_CHECK ? "check_failed " + msg : "error", none, msg);
}

// shim mode: thread 0 is leaving the process (main returned); treat as the end of the run
void Kernel::finishFromMainExit() {
    host.mutex_lock(&mu);
    SchedPoint none;
    none.step = st.step;
    finishRun(EXIT_FINISHED, "finished", none, "");
}

// ============================= ENDING A RUN =============================

// no thread is enabled but some are unfinished: classify, report and stop
void Kernel::finishDeadlock(const SchedPoint& last) {
    DeadlockInfo d = analyzeDeadlock(st);
    string finding = "deadlock " + d.signature;

    string why = sched->divergence(st.step, finding);
    if (!why.empty()) finishRun(EXIT_DIVERGENCE, finding, last, why);

    if (cfg.record) {
        string path = savedSchedulePath(EXIT_DEADLOCK);
        string replay = cfg.replay_prefix + path + cfg.replay_suffix;
        string report = formatReport(d, st.step, cycle_step, path, replay);
        if (!lockdep_report.empty()) report += lockdep_report;
        if (!cfg.report_path.empty() && !writeTextFile(cfg.report_path, report)) {
            fprintf(stderr, "interweave: cannot write report %s\n", cfg.report_path.c_str());
        }
        if (!cfg.quiet) fputs(report.c_str(), stdout);
    }
    finishRun(EXIT_DEADLOCK, finding, last, "");
}

// schedule file to write for this run ("" for none)
string Kernel::savedSchedulePath(int code) {
    if (!cfg.save_path.empty()) return cfg.save_path;
    if (code == EXIT_DEADLOCK) return cfg.program + ".deadlock.sched";
    return "";
}

// write the log, trace and schedule file of this run
void Kernel::writeOutputs(int code, const string& finding, const string& sched_path) {
    (void)code;
    if (!cfg.log_path.empty() && !log.writeTo(cfg.log_path)) {
        fprintf(stderr, "interweave: cannot write log %s\n", cfg.log_path.c_str());
    }
    if (!cfg.trace_path.empty() && !writeTextFile(cfg.trace_path, trace)) {
        fprintf(stderr, "interweave: cannot write trace %s\n", cfg.trace_path.c_str());
    }
    if (!sched_path.empty()) {
        ScheduleFile s;
        s.program = cfg.program;
        s.seed = cfg.rand_seed;
        s.prog_arg = cfg.prog_arg;
        s.choices = choices;
        s.ops = chosen_ops;
        s.finding = finding;
        if (!saveSchedule(sched_path, s)) {
            fprintf(stderr, "interweave: cannot write schedule %s\n", sched_path.c_str());
        }
    }
}

// end the execution: tell the scheduler, write outputs, leave the process with code
void Kernel::finishRun(int code, const string& finding, const SchedPoint& last, const string& message) {
    string msg = message;
    if (code != EXIT_DIVERGENCE && code != EXIT_INTERNAL) {
        string why = sched->divergence(st.step, finding);
        if (!why.empty()) {
            code = EXIT_DIVERGENCE;
            msg = why;
        }
    }

    sched->finished(code, finding, last);
    if (cfg.record) {
        bool keep = code == EXIT_FINISHED || code == EXIT_DEADLOCK || code == EXIT_CHECK;
        writeOutputs(code, finding, keep ? savedSchedulePath(code) : "");
        if (!lockdep_report.empty() && code != EXIT_DEADLOCK && !cfg.quiet) fputs(lockdep_report.c_str(), stdout);
    }
    if (!msg.empty() && (cfg.record || code == EXIT_INTERNAL)) fprintf(stderr, "interweave: %s\n", msg.c_str());
    fflush(stdout);
    fflush(stderr);
    _exit(code);
}
