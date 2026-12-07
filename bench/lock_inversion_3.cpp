#include "interweave.h"

// ============================= THREE-THREAD LOCK CYCLE =============================
// three threads take a->b, b->c and c->a; no pair conflicts, but all three together can each
// hold their first lock and wait for the next. SMALL: iw_main is the third thread (3 threads).
// FULL: three spawned workers and iw_main joins them (4 threads).

static iw_mutex_t locks[3];

// take locks[first] then locks[second], release in reverse
static void takePair(int first, int second) {
    iw_lock(locks[first]);
    iw_lock(locks[second]);
    iw_unlock(locks[second]);
    iw_unlock(locks[first]);
}

// worker taking a->b
static void takeAB(void*) { takePair(0, 1); }

// worker taking b->c
static void takeBC(void*) { takePair(1, 2); }

// worker taking c->a
static void takeCA(void*) { takePair(2, 0); }

// create the three locks and start the cycle
void iw_main() {
    for (int i = 0; i < 3; i++) locks[i] = iw_mutex_create();
#ifdef IW_SMALL
    iw_spawn(takeAB, nullptr);
    iw_spawn(takeBC, nullptr);
    takeCA(nullptr);
#else
    iw_tid_t a = iw_spawn(takeAB, nullptr);
    iw_tid_t b = iw_spawn(takeBC, nullptr);
    iw_tid_t c = iw_spawn(takeCA, nullptr);
    iw_join(a);
    iw_join(b);
    iw_join(c);
#endif
}
