#include "interweave.h"

// ============================= TWO-LOCK INVERSION =============================
// one thread takes a then b, the other b then a; deadlocks if each gets its first lock

static iw_mutex_t lock_a;
static iw_mutex_t lock_b;

// take a, then b
static void takeAB(void*) {
    iw_lock(lock_a);
    iw_lock(lock_b);
    iw_unlock(lock_b);
    iw_unlock(lock_a);
}

// take b, then a
static void takeBA(void*) {
    iw_lock(lock_b);
    iw_lock(lock_a);
    iw_unlock(lock_a);
    iw_unlock(lock_b);
}

// create both locks and start the two threads
void iw_main() {
    lock_a = iw_mutex_create();
    lock_b = iw_mutex_create();
    iw_spawn(takeAB, nullptr);
    iw_spawn(takeBA, nullptr);
}
