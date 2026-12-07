#include "interweave.h"

// ============================= SEMAPHORE INITIALISED TO ZERO =============================
// a semaphore used as a lock is created with count 0 instead of 1: every thread waits forever.
// SMALL and FULL are the same program: iw_main spawns two workers (3 threads).

static iw_sem_t gate;
static int shared = 0;

// enter the "critical section" guarded by the semaphore
static void worker(void*) {
    iw_sem_wait(gate);
    shared++;
    iw_sem_post(gate);
}

// create the semaphore with the wrong count and start the workers
void iw_main() {
    gate = iw_sem_init(0);      // bug: should be 1
    iw_spawn(worker, nullptr);
    iw_spawn(worker, nullptr);
}
