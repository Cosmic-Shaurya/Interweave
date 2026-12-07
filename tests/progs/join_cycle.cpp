#include "interweave.h"

// ============================= JOIN CYCLE =============================
// two threads join each other: wait-for edges through JOIN form a cycle

static iw_tid_t first = -1, second = -1;
static iw_sem_t started;

// wait until both ids are known, then join the other thread
static void joiner(void* arg) {
    iw_sem_wait(started);
    iw_join(arg ? first : second);
}

// spawn both, publish their ids, let them start
void iw_main() {
    started = iw_sem_init(0);
    first = iw_spawn(joiner, nullptr);
    second = iw_spawn(joiner, (void*)1L);
    iw_sem_post(started);
    iw_sem_post(started);
}
