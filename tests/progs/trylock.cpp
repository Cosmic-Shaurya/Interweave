#include "interweave.h"

// ============================= TRYLOCK =============================
// trylock succeeds exactly when the mutex is free: on a free mutex, never on one held by another
// thread, and never on one the caller already holds (no recursion)

static iw_mutex_t lock_m;
static bool main_holds = false;     // written only by thread 0 while it holds lock_m

// try the lock while thread 0 may or may not hold it; the result must match its state
static void prober(void*) {
    for (int i = 0; i < 3; i++) {
        bool got = iw_trylock(lock_m);
        // no scheduling point between the trylock executing and this thread resuming
        iw_check(got == !main_holds, "trylock result does not match the mutex state");
        if (got) {
            iw_check(!iw_trylock(lock_m), "trylock on a mutex the caller holds must fail");
            iw_unlock(lock_m);
        }
        iw_yield();
    }
}

// take and release the lock a few times while the prober runs
void iw_main() {
    lock_m = iw_mutex_create();
    iw_check(iw_trylock(lock_m), "trylock on a fresh mutex must succeed");
    iw_unlock(lock_m);

    iw_spawn(prober, nullptr);
    for (int i = 0; i < 3; i++) {
        iw_lock(lock_m);
        main_holds = true;
        iw_yield();
        iw_unlock(lock_m);
        main_holds = false;     // set after the unlock so it is true whenever the mutex is held
    }
}
