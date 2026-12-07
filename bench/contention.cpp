#include "interweave.h"

// ============================= CONSISTENT-ORDER CONTENTION (control) =============================
// threads take overlapping subsets of three locks, always in the order a < b < c, so they contend
// heavily but can never deadlock.
// SMALL: iw_main and 2 spawned workers, about 4 lock calls each (3 threads).
// FULL: 4 spawned workers, each taking two nested pairs, iw_main joins them (5 threads).

static iw_mutex_t locks[3];
static int work[3];

// take the locks with ids lo < hi, do some work, release
static void nested(int lo, int hi) {
    iw_lock(locks[lo]);
    iw_lock(locks[hi]);
    work[lo]++;
    work[hi]++;
    iw_unlock(locks[hi]);
    iw_unlock(locks[lo]);
}

// worker w: SMALL takes one pair, FULL takes two pairs
static void worker(void* arg) {
    int w = (int)(long)arg;
    nested(w % 3 == 2 ? 0 : w % 3, w % 3 == 2 ? 2 : w % 3 + 1);   // pairs (0,1) (1,2) (0,2) ...
#ifndef IW_SMALL
    nested(0, 2 - w % 2);
#endif
}

// create the locks and run the workers
void iw_main() {
    for (int i = 0; i < 3; i++) locks[i] = iw_mutex_create();
#ifdef IW_SMALL
    iw_spawn(worker, (void*)0L);
    iw_spawn(worker, (void*)1L);
    worker((void*)2L);
#else
    iw_tid_t t[4];
    for (int i = 0; i < 4; i++) t[i] = iw_spawn(worker, (void*)(long)i);
    for (int i = 0; i < 4; i++) iw_join(t[i]);
#endif
}
