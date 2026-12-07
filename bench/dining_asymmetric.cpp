#include "interweave.h"

// dining philosophers, even ones left fork first and odd ones right fork first (control)
#define PHILOSOPHERS 4
#ifdef IW_SMALL
#undef PHILOSOPHERS
#define PHILOSOPHERS 3
#endif
#define STRATEGY ASYMMETRIC
#define ROUNDS 1
#include "dining_common.inc"
