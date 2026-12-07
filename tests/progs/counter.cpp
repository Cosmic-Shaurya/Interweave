#include "interweave.h"

// ============================= MUTUAL EXCLUSION =============================
// three threads increment a shared counter with a yield between the read and the write; the lock
// must make every increment count. The last thread to finish checks the total.

#define THREADS 3
#define ROUNDS 3

static iw_mutex_t lock_c;
static int counter = 0;
static int finished = 0;

// increment the counter ROUNDS times, then record that this thread is done
static void worker(void*) {
    for (int i = 0; i < ROUNDS; i++) {
        iw_lock(lock_c);
        int seen = counter;
        iw_yield();
        counter = seen + 1;
        iw_unlock(lock_c);
    }
    iw_lock(lock_c);
    finished++;
    if (finished == THREADS) iw_check(counter == THREADS * ROUNDS, "lost update under the lock");
    iw_unlock(lock_c);
}

// create the lock and start the workers
void iw_main() {
    lock_c = iw_mutex_create();
    for (int i = 0; i < THREADS; i++) iw_spawn(worker, nullptr);
}
