#include "interweave.h"

// ============================= DETERMINISTIC SOURCES =============================
// each thread draws from its own iw_rand generator and reads its own iw_time clock. The test
// script checks that every thread's draws are the same under every schedule, and the program
// checks that iw_time counts only the calling thread's syscalls.

static iw_mutex_t locks[2];

// draw three numbers, take the two locks in a data-dependent order, check the local clock
static void worker(void*) {
    uint64_t t0 = iw_time();
    uint32_t a = iw_rand(100);
    uint32_t b = iw_rand(100);
    uint32_t c = iw_rand(2);
    iw_check(iw_time() == t0 + 4, "iw_time counts only this thread's syscalls");
    iw_lock(locks[c]);
    iw_lock(locks[1 - c]);
    iw_unlock(locks[1 - c]);
    iw_unlock(locks[c]);
    (void)a;
    (void)b;
}

// start three workers; lock order depends on each thread's own draws
void iw_main() {
    locks[0] = iw_mutex_create();
    locks[1] = iw_mutex_create();
    for (int i = 0; i < 3; i++) iw_spawn(worker, nullptr);
}
