#include "interweave.h"

// ============================= PRODUCER-CONSUMER (control) =============================
// correct bounded buffer: empty/full semaphores plus a mutex, never deadlocks.
// SMALL: one producer and one consumer of 2 items, buffer of 1, iw_main exits (3 threads).
// FULL: 2 producers and 2 consumers of 3 items each, buffer of 2, iw_main joins (5 threads).

#ifdef IW_SMALL
#define SLOTS 1
#define PAIRS 1
#define ITEMS 2
#else
#define SLOTS 2
#define PAIRS 2
#define ITEMS 3
#endif

static iw_sem_t empty_slots;
static iw_sem_t full_slots;
static iw_mutex_t lock_b;
static int count = 0;

// produce ITEMS items
static void producer(void*) {
    for (int i = 0; i < ITEMS; i++) {
        iw_sem_wait(empty_slots);
        iw_lock(lock_b);
        count++;
        iw_check(count <= SLOTS, "buffer overflow");
        iw_unlock(lock_b);
        iw_sem_post(full_slots);
    }
}

// consume ITEMS items
static void consumer(void*) {
    for (int i = 0; i < ITEMS; i++) {
        iw_sem_wait(full_slots);
        iw_lock(lock_b);
        count--;
        iw_check(count >= 0, "buffer underflow");
        iw_unlock(lock_b);
        iw_sem_post(empty_slots);
    }
}

// set up the buffer and run the producers and consumers
void iw_main() {
    empty_slots = iw_sem_init(SLOTS);
    full_slots = iw_sem_init(0);
    lock_b = iw_mutex_create();
#ifdef IW_SMALL
    iw_spawn(producer, nullptr);
    iw_spawn(consumer, nullptr);
#else
    iw_tid_t t[2 * PAIRS];
    for (int i = 0; i < PAIRS; i++) {
        t[2 * i] = iw_spawn(producer, nullptr);
        t[2 * i + 1] = iw_spawn(consumer, nullptr);
    }
    for (int i = 0; i < 2 * PAIRS; i++) iw_join(t[i]);
#endif
}
