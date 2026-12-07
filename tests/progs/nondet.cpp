#include "interweave.h"

#include <time.h>

// ============================= HIDDEN NONDETERMINISM (negative test) =============================
// breaks ground rule 2 on purpose: the wall clock decides which lock a thread takes, so replaying
// a prefix can reach a different state. The explorer must stop loudly instead of trusting it.

static iw_mutex_t a, b;

// take a or b depending on the clock
static void worker(void*) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    iw_mutex_t m = (ts.tv_nsec / 1000) % 2 ? a : b;
    iw_lock(m);
    iw_unlock(m);
}

// start two workers
void iw_main() {
    a = iw_mutex_create();
    b = iw_mutex_create();
    iw_spawn(worker, nullptr);
    iw_spawn(worker, nullptr);
}
