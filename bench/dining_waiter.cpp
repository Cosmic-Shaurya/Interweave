#include "interweave.h"

// naive fork order, but a waiter semaphore seats at most N-1 philosophers (control)
#define PHILOSOPHERS 4
#ifdef IW_SMALL
#undef PHILOSOPHERS
#define PHILOSOPHERS 2      // 3 philosophers plus the semaphore is too large for brute force
#endif
#define STRATEGY WAITER
#define ROUNDS 1
#include "dining_common.inc"
