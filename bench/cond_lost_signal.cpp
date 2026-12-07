#include "interweave.h"

// ============================= LOST SIGNAL =============================
// the waiter calls cond_wait without checking a predicate. If the signal comes before the wait,
// nobody is queued, the signal is lost and the waiter sleeps forever.
// SMALL and FULL are the same program: iw_main spawns the waiter and the signaller (3 threads).

static iw_mutex_t lock_m;
static iw_cond_t cond_c;

// wait once, with no predicate (the bug)
static void waiter(void*) {
    iw_lock(lock_m);
    iw_cond_wait(cond_c, lock_m);
    iw_unlock(lock_m);
}

// signal once
static void signaller(void*) {
    iw_lock(lock_m);
    iw_cond_signal(cond_c);
    iw_unlock(lock_m);
}

// create the lock and condvar and start both threads
void iw_main() {
    lock_m = iw_mutex_create();
    cond_c = iw_cond_create();
    iw_spawn(waiter, nullptr);
    iw_spawn(signaller, nullptr);
}
