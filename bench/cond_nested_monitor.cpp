#include "interweave.h"

// ============================= NESTED MONITOR =============================
// the waiter holds an outer lock while it waits on a condvar of an inner lock. cond_wait releases
// only the inner lock, so the signaller blocks on the outer lock and can never signal.
// SMALL and FULL are the same program: iw_main spawns the waiter and the signaller (3 threads).

static iw_mutex_t outer;
static iw_mutex_t inner;
static iw_cond_t cond_c;
static bool flag = false;

// wait for the flag while still holding the outer lock
static void waiter(void*) {
    iw_lock(outer);
    iw_lock(inner);
    while (!flag) iw_cond_wait(cond_c, inner);
    iw_unlock(inner);
    iw_unlock(outer);
}

// set the flag and signal; needs the outer lock first
static void signaller(void*) {
    iw_lock(outer);
    iw_lock(inner);
    flag = true;
    iw_cond_signal(cond_c);
    iw_unlock(inner);
    iw_unlock(outer);
}

// create the monitor and start both threads
void iw_main() {
    outer = iw_mutex_create();
    inner = iw_mutex_create();
    cond_c = iw_cond_create();
    iw_spawn(waiter, nullptr);
    iw_spawn(signaller, nullptr);
}
