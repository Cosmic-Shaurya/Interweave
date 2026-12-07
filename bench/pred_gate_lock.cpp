#include "interweave.h"

// ============================= GATED INVERSION (prediction control) =============================
// a->b and b->a, but both threads take a gate lock g first, so the cycle can never form. The
// lock-order graph has the cycle; the gate-lock filter removes it. Deadlock-free.
// SMALL and FULL are the same program (3 threads).

static iw_mutex_t gate, a, b;

// g, then x, then y
static void gated(iw_mutex_t x, iw_mutex_t y) {
    iw_lock(gate);
    iw_lock(x);
    iw_lock(y);
    iw_unlock(y);
    iw_unlock(x);
    iw_unlock(gate);
}

// a then b under the gate
static void takeAB(void*) { gated(a, b); }

// b then a under the gate
static void takeBA(void*) { gated(b, a); }

// create the locks and start both threads
void iw_main() {
    gate = iw_mutex_create();
    a = iw_mutex_create();
    b = iw_mutex_create();
    iw_spawn(takeAB, nullptr);
    iw_spawn(takeBA, nullptr);
}
