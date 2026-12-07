#include "interweave.h"

// ============================= API MISUSE =============================
// unlocking a mutex the thread does not hold is a program error (exit 12), not a silent no-op

// unlock a mutex that nobody holds
void iw_main() {
    iw_mutex_t m = iw_mutex_create();
    iw_unlock(m);
}
