#pragma once

#include "sched/scheduler.h"

// ============================= INDEPENDENCE RELATION =============================
// two operations of different threads are independent when executing them in either order from
// a state where both are enabled gives the same state, and neither can enable or disable the
// other. Here: ops are dependent when they touch a common object; COND_WAIT touches its condvar
// and its mutex; SPAWN t and JOIN t are dependent with everything thread t does; creations share
// one ALLOC object (ids come from a counter); RAND, TIME and YIELD touch nothing shared.

// object keys touched by op when executed by tid; returns how many were written to keys (<= 2)
int opObjects(const Op& op, int tid, uint32_t keys[2]);

// a and b (by their threads) do not commute: same thread, shared object, or spawn/join of the other's thread
bool dependent(const PendingOp& a, const PendingOp& b);

// a and b could both be enabled in some state (false only when that is impossible)
bool mayBeCoEnabled(const PendingOp& a, const PendingOp& b);
