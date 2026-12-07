#include "explore/dependence.h"

// object classes in the top bits of a key
#define KEY_MUTEX    (1u << 28)
#define KEY_SEM      (2u << 28)
#define KEY_COND     (3u << 28)
#define KEY_THREAD   (4u << 28)
#define KEY_ALLOC    (5u << 28)
#define KEY_SPAWNCTR (6u << 28)

// object keys touched by op when executed by tid; returns how many were written to keys (<= 2)
int opObjects(const Op& op, int tid, uint32_t keys[2]) {
    switch (op.kind) {
        case OP_LOCK:
        case OP_TRYLOCK:
        case OP_UNLOCK:
            keys[0] = KEY_MUTEX | op.obj;
            return 1;
        case OP_SEM_WAIT:
        case OP_SEM_POST:
            keys[0] = KEY_SEM | op.obj;
            return 1;
        case OP_COND_SIGNAL:
        case OP_COND_BROADCAST:
            keys[0] = KEY_COND | op.obj;
            return 1;
        case OP_COND_WAIT:
            keys[0] = KEY_COND | op.obj;
            if (op.phase == PHASE_COND_SLEEP) return 1;
            keys[1] = KEY_MUTEX | op.obj2;      // releases the mutex while joining the queue
            return 2;
        case OP_JOIN:
            keys[0] = KEY_THREAD | op.obj;
            return 1;
        case OP_EXIT:
            keys[0] = KEY_THREAD | tid;
            return 1;
        case OP_MUTEX_INIT:
        case OP_SEM_INIT:
        case OP_COND_INIT:
            keys[0] = KEY_ALLOC;
            return 1;
        case OP_SPAWN:
            keys[0] = KEY_SPAWNCTR;
            return 1;
        default:
            return 0;                           // YIELD, RAND, TIME: thread-local
    }
}

// op a is a SPAWN or JOIN whose target thread is t
static bool targetsThread(const Op& a, int t) {
    return (a.kind == OP_SPAWN || a.kind == OP_JOIN) && a.obj == t;
}

// a and b (by their threads) do not commute: same thread, shared object, or spawn/join of the other's thread
bool dependent(const PendingOp& a, const PendingOp& b) {
    if (a.tid == b.tid) return true;
    if (targetsThread(a.op, b.tid) || targetsThread(b.op, a.tid)) return true;
    uint32_t ka[2], kb[2];
    int na = opObjects(a.op, a.tid, ka);
    int nb = opObjects(b.op, b.tid, kb);
    for (int i = 0; i < na; i++) {
        for (int j = 0; j < nb; j++) {
            if (ka[i] == kb[j]) return true;
        }
    }
    return false;
}

// how an op constrains its mutex: 0 none, 1 needs it free (LOCK), 2 needs to hold it (UNLOCK, COND_WAIT)
static int mutexNeed(const Op& op, int& m) {
    if (op.kind == OP_LOCK) {
        m = op.obj;
        return 1;
    }
    if (op.kind == OP_UNLOCK) {
        m = op.obj;
        return 2;
    }
    if (op.kind == OP_COND_WAIT && op.phase != PHASE_COND_SLEEP) {
        m = op.obj2;
        return 2;
    }
    return 0;
}

// a and b could both be enabled in some state (false only when that is impossible)
bool mayBeCoEnabled(const PendingOp& a, const PendingOp& b) {
    // a sleeping waiter is never enabled
    if (a.op.kind == OP_COND_WAIT && a.op.phase == PHASE_COND_SLEEP) return false;
    if (b.op.kind == OP_COND_WAIT && b.op.phase == PHASE_COND_SLEEP) return false;
    // thread t does not exist before SPAWN t; JOIN t is enabled only after t has finished
    if (targetsThread(a.op, b.tid) || targetsThread(b.op, a.tid)) return false;
    if (a.op.kind == OP_JOIN && b.op.kind == OP_EXIT && a.op.obj == b.tid) return false;
    if (b.op.kind == OP_JOIN && a.op.kind == OP_EXIT && b.op.obj == a.tid) return false;

    // on one mutex: an op that needs it held excludes any other thread's op that needs it free or held
    int ma = -1, mb = -1;
    int na = mutexNeed(a.op, ma), nb = mutexNeed(b.op, mb);
    if (na && nb && ma == mb && (na == 2 || nb == 2)) return false;
    return true;
}
