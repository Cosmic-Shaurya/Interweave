#include "interweave.h"

// ============================= SEMAPHORE PRODUCER-CONSUMER =============================
// a bounded buffer of 2 slots guarded by empty/full semaphores and a mutex; one producer, one
// consumer, 5 items. Items must arrive in order and the buffer must never over- or underflow.

#define SLOTS 2
#define ITEMS 5

static iw_sem_t empty_slots;
static iw_sem_t full_slots;
static iw_mutex_t lock_b;
static int buffer[SLOTS];
static int head = 0, tail = 0, count = 0;

// put items 1..ITEMS into the buffer
static void producer(void*) {
    for (int i = 1; i <= ITEMS; i++) {
        iw_sem_wait(empty_slots);
        iw_lock(lock_b);
        iw_check(count < SLOTS, "producer overflowed the buffer");
        buffer[tail] = i;
        tail = (tail + 1) % SLOTS;
        count++;
        iw_unlock(lock_b);
        iw_sem_post(full_slots);
    }
}

// take ITEMS items and check their order
static void consumer(void*) {
    for (int i = 1; i <= ITEMS; i++) {
        iw_sem_wait(full_slots);
        iw_lock(lock_b);
        iw_check(count > 0, "consumer underflowed the buffer");
        iw_check(buffer[head] == i, "items out of order");
        head = (head + 1) % SLOTS;
        count--;
        iw_unlock(lock_b);
        iw_sem_post(empty_slots);
    }
}

// set up the semaphores and run one producer and one consumer to completion
void iw_main() {
    empty_slots = iw_sem_init(SLOTS);
    full_slots = iw_sem_init(0);
    lock_b = iw_mutex_create();
    iw_tid_t p = iw_spawn(producer, nullptr);
    iw_tid_t c = iw_spawn(consumer, nullptr);
    iw_join(p);
    iw_join(c);
    iw_check(count == 0, "buffer empty at the end");
}
