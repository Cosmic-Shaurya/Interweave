#include "sched/scheduler.h"

// ============================= RANDOM NUMBERS =============================

// advance state and return the next 64-bit value
uint64_t splitmix64(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// value in [0, bound) from state
uint32_t randBelow(uint64_t& state, uint32_t bound) {
    if (bound == 0) return 0;
    return (uint32_t)(splitmix64(state) % bound);
}

// ============================= HELPERS =============================

// index of tid in an enabled list, or -1
int findTid(const vector<PendingOp>& enabled, int tid) {
    for (size_t i = 0; i < enabled.size(); i++) {
        if (enabled[i].tid == tid) return (int)i;
    }
    return -1;
}

// deterministic fallback: keep running the current thread if enabled, else the lowest tid
int fallbackPick(int current, const vector<PendingOp>& enabled) {
    if (current >= 0 && findTid(enabled, current) >= 0) return current;
    return enabled[0].tid;      // enabled lists are sorted by tid
}

// ============================= ROUND ROBIN =============================

// the next enabled tid after the last one chosen, wrapping around
int RoundRobinScheduler::pick(int step, const vector<PendingOp>& enabled) {
    (void)step;
    int choice = enabled[0].tid;
    for (const PendingOp& p : enabled) {
        if (p.tid > last) {
            choice = p.tid;
            break;
        }
    }
    last = choice;
    return choice;
}

// ============================= SEEDED RANDOM =============================

// seed the generator; the same seed always gives the same choices
RandomScheduler::RandomScheduler(uint64_t seed) : rng(seed) {}

// uniform choice among the enabled threads
int RandomScheduler::pick(int step, const vector<PendingOp>& enabled) {
    (void)step;
    return enabled[randBelow(rng, enabled.size())].tid;
}
