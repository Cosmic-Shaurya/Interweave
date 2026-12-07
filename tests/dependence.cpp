#include "explore/dependence.h"

#include <cstdio>

// ============================= INDEPENDENCE RELATION UNIT TEST =============================

static int failures = 0;

// report one expectation
static void expect(bool cond, const char* what) {
    printf("%s  %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) failures++;
}

// pending op of thread tid
static PendingOp P(int tid, uint8_t kind, int obj = -1, int obj2 = -1) {
    return {tid, makeOp(kind, obj, obj2)};
}

// check the relation on hand-picked pairs
int main() {
    expect(dependent(P(1, OP_LOCK, 0), P(1, OP_LOCK, 1)), "same thread: always dependent");
    expect(dependent(P(1, OP_LOCK, 0), P(2, OP_LOCK, 0)), "LOCK m0 / LOCK m0: dependent");
    expect(!dependent(P(1, OP_LOCK, 0), P(2, OP_LOCK, 1)), "LOCK m0 / LOCK m1: independent");
    expect(dependent(P(1, OP_UNLOCK, 0), P(2, OP_TRYLOCK, 0)), "UNLOCK m0 / TRYLOCK m0: dependent");
    expect(dependent(P(1, OP_COND_WAIT, 0, 3), P(2, OP_LOCK, 3)), "COND_WAIT c0,m3 / LOCK m3: dependent (releases m3)");
    expect(dependent(P(1, OP_COND_WAIT, 0, 3), P(2, OP_COND_SIGNAL, 0)), "COND_WAIT c0 / SIGNAL c0: dependent");
    expect(!dependent(P(1, OP_COND_WAIT, 0, 3), P(2, OP_LOCK, 4)), "COND_WAIT c0,m3 / LOCK m4: independent");
    expect(dependent(P(1, OP_SEM_WAIT, 2), P(2, OP_SEM_POST, 2)), "SEM_WAIT s2 / SEM_POST s2: dependent");
    expect(!dependent(P(1, OP_SEM_WAIT, 2), P(2, OP_SEM_POST, 1)), "SEM_WAIT s2 / SEM_POST s1: independent");
    expect(dependent(P(0, OP_SPAWN, 3), P(3, OP_LOCK, 0)), "SPAWN t3 / any op of t3: dependent");
    expect(dependent(P(0, OP_JOIN, 3), P(3, OP_EXIT)), "JOIN t3 / EXIT of t3: dependent");
    expect(dependent(P(0, OP_JOIN, 3), P(3, OP_RAND)), "JOIN t3 / RAND of t3: dependent (everything in t3)");
    expect(!dependent(P(0, OP_JOIN, 3), P(2, OP_EXIT)), "JOIN t3 / EXIT of t2: independent");
    expect(dependent(P(0, OP_SPAWN, 3), P(1, OP_SPAWN, 3)), "two SPAWNs: dependent (tid counter)");
    expect(dependent(P(0, OP_MUTEX_INIT, 2), P(1, OP_SEM_INIT, 0)), "two creations: dependent (id counters)");
    expect(!dependent(P(1, OP_RAND), P(2, OP_RAND)), "RAND / RAND of another thread: independent");
    expect(!dependent(P(1, OP_TIME), P(2, OP_LOCK, 0)), "TIME / LOCK: independent");
    expect(!dependent(P(1, OP_YIELD), P(2, OP_UNLOCK, 0)), "YIELD / UNLOCK: independent");

    expect(mayBeCoEnabled(P(1, OP_LOCK, 0), P(2, OP_LOCK, 0)), "LOCK m0 / LOCK m0: co-enabled (both wait for a free m0)");
    expect(!mayBeCoEnabled(P(1, OP_LOCK, 0), P(2, OP_UNLOCK, 0)), "LOCK m0 / UNLOCK m0 by another: never co-enabled");
    expect(!mayBeCoEnabled(P(1, OP_UNLOCK, 0), P(2, OP_UNLOCK, 0)), "UNLOCK m0 / UNLOCK m0: never co-enabled");
    expect(mayBeCoEnabled(P(1, OP_TRYLOCK, 0), P(2, OP_UNLOCK, 0)), "TRYLOCK m0 / UNLOCK m0: co-enabled");
    expect(!mayBeCoEnabled(P(1, OP_COND_WAIT, 0, 3), P(2, OP_LOCK, 3)), "COND_WAIT c0,m3 / LOCK m3: never co-enabled");
    expect(!mayBeCoEnabled(P(0, OP_JOIN, 3), P(3, OP_EXIT)), "JOIN t3 / EXIT of t3: never co-enabled");
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
