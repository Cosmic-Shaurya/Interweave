#include "interweave.h"

// ============================= WRONG SIGNALLING PREDICATE =============================
// consumers wait correctly (while count == 0), but the producer signals only when the count goes
// from 0 to 1. With two consumers waiting, the second item adds no signal: one consumer takes an
// item and the other sleeps forever although an item is available.
// SMALL: iw_main is the producer of 2 items, 2 consumers (3 threads).
// FULL: 1 producer of 3 items, 3 consumers, iw_main joins them (5 threads).

#ifdef IW_SMALL
#define CONSUMERS 2
#else
#define CONSUMERS 3
#endif
#define PRODUCERS 1
#define ITEMS_EACH CONSUMERS

static iw_mutex_t lock_m;
static iw_cond_t not_empty;
static int count = 0;

// add ITEMS_EACH items, signalling only on the empty -> non-empty transition (the bug)
static void producer(void*) {
    for (int i = 0; i < ITEMS_EACH; i++) {
        iw_lock(lock_m);
        count++;
        if (count == 1) iw_cond_signal(not_empty);
        iw_unlock(lock_m);
    }
}

// take one item, waiting while the buffer is empty
static void consumer(void*) {
    iw_lock(lock_m);
    while (count == 0) iw_cond_wait(not_empty, lock_m);
    count--;
    iw_unlock(lock_m);
}

// start consumers and producers (exactly one item per consumer is produced)
void iw_main() {
    lock_m = iw_mutex_create();
    not_empty = iw_cond_create();
#ifdef IW_SMALL
    for (int i = 0; i < CONSUMERS; i++) iw_spawn(consumer, nullptr);
    producer(nullptr);
#else
    iw_tid_t t[CONSUMERS + PRODUCERS];
    for (int i = 0; i < CONSUMERS; i++) t[i] = iw_spawn(consumer, nullptr);
    for (int i = 0; i < PRODUCERS; i++) t[CONSUMERS + i] = iw_spawn(producer, nullptr);
    for (int i = 0; i < CONSUMERS + PRODUCERS; i++) iw_join(t[i]);
#endif
}
