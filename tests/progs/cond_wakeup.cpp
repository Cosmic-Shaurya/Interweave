#include "interweave.h"

// ============================= CONDITION VARIABLES =============================
// waiters use the correct "while (!predicate) wait" loop. Checks: cond_wait releases the mutex
// (otherwise the signaller could never lock it and the run would deadlock), a woken waiter holds
// the mutex again when cond_wait returns, signal wakes one waiter and broadcast wakes all.

static iw_mutex_t lock_m;
static iw_cond_t cond_c;
static int ready = 0;               // number of tokens handed out by the signaller
static int woken = 0;
static bool go_all = false;

// wait for one token with the predicate loop, then consume it
static void tokenWaiter(void*) {
    iw_lock(lock_m);
    while (ready == 0) iw_cond_wait(cond_c, lock_m);
    iw_check(!iw_trylock(lock_m), "mutex must be held again after cond_wait returns");
    ready--;
    woken++;
    iw_unlock(lock_m);
}

// wait for the broadcast flag
static void flagWaiter(void*) {
    iw_lock(lock_m);
    while (!go_all) iw_cond_wait(cond_c, lock_m);
    woken++;
    iw_unlock(lock_m);
}

// hand out two tokens with signal, then release everyone with broadcast
void iw_main() {
    lock_m = iw_mutex_create();
    cond_c = iw_cond_create();
    iw_tid_t a = iw_spawn(tokenWaiter, nullptr);
    iw_tid_t b = iw_spawn(tokenWaiter, nullptr);
    iw_tid_t c = iw_spawn(flagWaiter, nullptr);

    for (int i = 0; i < 2; i++) {
        iw_lock(lock_m);
        ready++;
        iw_cond_signal(cond_c);
        iw_unlock(lock_m);
    }
    iw_lock(lock_m);
    go_all = true;
    iw_cond_broadcast(cond_c);
    iw_unlock(lock_m);

    iw_join(a);
    iw_join(b);
    iw_join(c);
    iw_check(woken == 3 && ready == 0, "every waiter woke exactly once");
}
