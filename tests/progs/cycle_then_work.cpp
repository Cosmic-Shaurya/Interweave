#include "interweave.h"

// ============================= CYCLE WHILE OTHERS RUN =============================
// t1 and t2 deadlock on two locks while t3 keeps working; the detector notes the step at which
// the cycle formed and reports the deadlock once t3 has finished and nothing can run

static iw_mutex_t a, b;

// a then b
static void takeAB(void*) {
    iw_lock(a);
    iw_yield();
    iw_lock(b);
    iw_unlock(b);
    iw_unlock(a);
}

// b then a
static void takeBA(void*) {
    iw_lock(b);
    iw_yield();
    iw_lock(a);
    iw_unlock(a);
    iw_unlock(b);
}

// independent work
static void busy(void*) {
    for (int i = 0; i < 6; i++) iw_yield();
}

// start the inversion pair and the busy thread
void iw_main() {
    a = iw_mutex_create();
    b = iw_mutex_create();
    iw_spawn(takeAB, nullptr);
    iw_spawn(takeBA, nullptr);
    iw_spawn(busy, nullptr);
}
