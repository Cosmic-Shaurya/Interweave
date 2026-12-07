#include "interweave.h"

// ============================= ONE THREAD, BOTH ORDERS (prediction control) =============================
// a single worker takes a->b and later b->a; another thread only uses a. One thread cannot
// deadlock with itself: the distinct-threads filter removes the cycle. Deadlock-free.
// SMALL and FULL are the same program (3 threads).

static iw_mutex_t a, b;

// both orders, one after the other
static void bothOrders(void*) {
    iw_lock(a);
    iw_lock(b);
    iw_unlock(b);
    iw_unlock(a);
    iw_lock(b);
    iw_lock(a);
    iw_unlock(a);
    iw_unlock(b);
}

// only a
static void onlyA(void*) {
    iw_lock(a);
    iw_unlock(a);
}

// create the locks and start both threads
void iw_main() {
    a = iw_mutex_create();
    b = iw_mutex_create();
    iw_spawn(bothOrders, nullptr);
    iw_spawn(onlyA, nullptr);
}
