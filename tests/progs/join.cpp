#include "interweave.h"

// ============================= JOIN =============================
// join waits for the target to finish: results written by a worker are visible after the join,
// joining an already finished thread returns at once, and a thread can join a sibling

static iw_mutex_t lock_r;
static int results[3] = {0, 0, 0};
static iw_tid_t first_worker = -1;

// write this worker's result
static void worker(void* arg) {
    int id = (int)(long)arg;
    iw_yield();
    iw_lock(lock_r);
    results[id] = id + 10;
    iw_unlock(lock_r);
}

// join the first worker from another thread, then check its result
static void sibling(void*) {
    iw_join(first_worker);
    iw_lock(lock_r);
    iw_check(results[0] == 10, "sibling join: result visible after join");
    iw_unlock(lock_r);
}

// spawn, join and check every result
void iw_main() {
    lock_r = iw_mutex_create();
    first_worker = iw_spawn(worker, (void*)0L);
    iw_tid_t s = iw_spawn(sibling, nullptr);
    iw_tid_t w1 = iw_spawn(worker, (void*)1L);
    iw_tid_t w2 = iw_spawn(worker, (void*)2L);
    iw_join(w1);
    iw_join(w2);
    iw_join(first_worker);
    iw_join(first_worker);      // already finished: must not block
    iw_join(s);
    for (int i = 0; i < 3; i++) iw_check(results[i] == i + 10, "result visible after join");
}
