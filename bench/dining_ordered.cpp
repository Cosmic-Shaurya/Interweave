#include "interweave.h"

// dining philosophers, lower-numbered fork first: a global lock order (control)
#define PHILOSOPHERS 4
#ifdef IW_SMALL
#undef PHILOSOPHERS
#define PHILOSOPHERS 3
#endif
#define STRATEGY ORDERED
#define ROUNDS 1
#include "dining_common.inc"
