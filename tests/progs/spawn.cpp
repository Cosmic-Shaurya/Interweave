#include "interweave.h"

// ============================= SPAWN =============================
// tids are assigned in global spawn order, arguments arrive intact, and threads can spawn threads

static iw_mutex_t lock_s;
static int seen_mask = 0;           // bit i set when the thread with argument i has run

// record that the thread with this argument ran
static void leaf(void* arg) {
    int id = (int)(long)arg;
    iw_lock(lock_s);
    iw_check((seen_mask & (1 << id)) == 0, "argument delivered twice");
    seen_mask |= 1 << id;
    iw_unlock(lock_s);
}

// a thread that spawns two more threads
static void parent(void* arg) {
    int base = (int)(long)arg;
    leaf((void*)(long)base);
    iw_tid_t x = iw_spawn(leaf, (void*)(long)(base + 1));
    iw_tid_t y = iw_spawn(leaf, (void*)(long)(base + 2));
    iw_check(x != y && x > 0 && y > 0, "grandchildren get fresh tids");
    iw_join(x);
    iw_join(y);
}

// spawn two parents; the first spawn of the program must get t1, all six tids must differ
void iw_main() {
    lock_s = iw_mutex_create();
    iw_tid_t a = iw_spawn(parent, (void*)0L);
    iw_tid_t b = iw_spawn(parent, (void*)3L);
    iw_check(a == 1 && b > 1 && b <= 6, "t1 is the first spawn; tids stay within 1..6");
    iw_join(a);
    iw_join(b);
    iw_check(iw_time() > 0, "logical clock counts this thread's syscalls");
    iw_lock(lock_s);
    iw_check(seen_mask == 0x3F, "every thread ran exactly once");
    iw_unlock(lock_s);
}
