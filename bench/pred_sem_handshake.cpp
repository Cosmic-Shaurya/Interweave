#include "interweave.h"

// ============================= INVERSION ORDERED BY A SEMAPHORE (prediction control) =============================
// t1 takes a->b and then posts a semaphore; t2 waits for it before taking b->a. The order is
// enforced by the handshake, which no lock-order filter can see: a false positive that only
// confirmation (exhaustive search finds no schedule) resolves. Deadlock-free.
// SMALL and FULL are the same program (3 threads).

static iw_mutex_t a, b;
static iw_sem_t done_first;

// a then b, then let the other thread go
static void first(void*) {
    iw_lock(a);
    iw_lock(b);
    iw_unlock(b);
    iw_unlock(a);
    iw_sem_post(done_first);
}

// wait for the first thread, then b then a
static void second(void*) {
    iw_sem_wait(done_first);
    iw_lock(b);
    iw_lock(a);
    iw_unlock(a);
    iw_unlock(b);
}

// create the locks and the handshake and start both threads
void iw_main() {
    a = iw_mutex_create();
    b = iw_mutex_create();
    done_first = iw_sem_init(0);
    iw_spawn(first, nullptr);
    iw_spawn(second, nullptr);
}
