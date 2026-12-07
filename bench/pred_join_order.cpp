#include "interweave.h"

// ============================= INVERSION SEPARATED BY JOIN (prediction control) =============================
// t1 takes a->b and is joined before t2, which takes b->a, is even spawned. The two orders can
// never overlap; only the thread-lifetime filter (spawn/join happens-before) removes the cycle.
// SMALL and FULL are the same program (3 threads over time, 2 at once).

static iw_mutex_t a, b;

// x then y
static void takePair(iw_mutex_t x, iw_mutex_t y) {
    iw_lock(x);
    iw_lock(y);
    iw_unlock(y);
    iw_unlock(x);
}

// a then b
static void takeAB(void*) { takePair(a, b); }

// b then a
static void takeBA(void*) { takePair(b, a); }

// run the two orders one after the other
void iw_main() {
    a = iw_mutex_create();
    b = iw_mutex_create();
    iw_join(iw_spawn(takeAB, nullptr));
    iw_join(iw_spawn(takeBA, nullptr));
}
