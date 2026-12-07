#include "interweave.h"

// ============================= NEGATIVE CONTROL =============================
// the same counter without the lock: some schedules must lose an update, which shows the
// mutual-exclusion test can fail

#define THREADS 3
#define ROUNDS 3

static int counter = 0;
static int finished = 0;

// increment without a lock; the yield lets another thread interleave between read and write
static void worker(void*) {
    for (int i = 0; i < ROUNDS; i++) {
        int seen = counter;
        iw_yield();
        counter = seen + 1;
    }
    finished++;
    if (finished == THREADS) iw_check(counter == THREADS * ROUNDS, "lost update without the lock");
}

// start the workers
void iw_main() {
    for (int i = 0; i < THREADS; i++) iw_spawn(worker, nullptr);
}
