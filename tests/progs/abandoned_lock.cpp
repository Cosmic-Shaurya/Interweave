#include "interweave.h"

// ============================= LOCK HELD BY A FINISHED THREAD =============================
// a thread exits while holding a lock; the waiter is stuck but there is no cycle, so the stuck
// check reports stuck_other rather than mislabelling it

static iw_mutex_t m;

// take the lock and leave without releasing it
static void leaker(void*) {
    iw_lock(m);
}

// wait for the leaker, then try to take the lock
void iw_main() {
    m = iw_mutex_create();
    iw_join(iw_spawn(leaker, nullptr));
    iw_lock(m);
}
