#include "interweave.h"

// ============================= TWO-LOCK INVERSION, FIXED =============================
// the fix suggested by --predict --suggest-fix: both threads acquire through iw_lock_all, which
// takes the locks in id order (a before b), so no thread ever holds b while waiting for a

static iw_mutex_t lock_a;
static iw_mutex_t lock_b;

// take a and b in the global order, release in reverse
static void takeAB(void*) {
    iw_mutex_t ms[] = {lock_a, lock_b};
    iw_lock_all(ms, 2);
    iw_unlock(lock_b);
    iw_unlock(lock_a);
}

// formerly b then a; now the same global order through iw_lock_all
static void takeBA(void*) {
    iw_mutex_t ms[] = {lock_b, lock_a};
    iw_lock_all(ms, 2);
    iw_unlock(lock_a);
    iw_unlock(lock_b);
}

// create both locks and start the two threads
void iw_main() {
    lock_a = iw_mutex_create();
    lock_b = iw_mutex_create();
    iw_spawn(takeAB, nullptr);
    iw_spawn(takeBA, nullptr);
}
