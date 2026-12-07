#include "interweave.h"

// ============================= SELF-DEADLOCK =============================
// locking a non-recursive mutex twice: a wait-for cycle of length one

// take the same lock twice
void iw_main() {
    iw_mutex_t m = iw_mutex_create();
    iw_lock(m);
    iw_lock(m);
}
