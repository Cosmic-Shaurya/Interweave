#include "kernel/kernel.h"
#include "../include/interweave.h"

#include <algorithm>

// ============================= PUBLIC API =============================
// each iw_* call announces its pending op and waits for the kernel to execute it

// fixed program argument given with --prog-arg (empty string if none); same for every execution
const char* iw_arg(void) {
    return g_kernel->config().prog_arg.c_str();
}

// start a new thread running fn(arg) and return its id
iw_tid_t iw_spawn(iw_thread_fn fn, void* arg) {
    return (iw_tid_t)g_kernel->syscall(makeOp(OP_SPAWN), fn, arg);
}

// wait until thread t has finished
void iw_join(iw_tid_t t) {
    g_kernel->syscall(makeOp(OP_JOIN, t));
}

// give the scheduler a chance to switch to another thread
void iw_yield(void) {
    g_kernel->syscall(makeOp(OP_YIELD));
}

// create a new unlocked mutex and return its id
iw_mutex_t iw_mutex_create(void) {
    return (iw_mutex_t)g_kernel->syscall(makeOp(OP_MUTEX_INIT));
}

// acquire m, waiting until it is free
void iw_lock(iw_mutex_t m) {
    g_kernel->syscall(makeOp(OP_LOCK, m));
}

// release m, which the calling thread must hold
void iw_unlock(iw_mutex_t m) {
    g_kernel->syscall(makeOp(OP_UNLOCK, m));
}

// acquire m and return true if it is free, otherwise return false without waiting
bool iw_trylock(iw_mutex_t m) {
    return g_kernel->syscall(makeOp(OP_TRYLOCK, m)) != 0;
}

// acquire all n mutexes in increasing id order (a global lock order), whatever order they are given in
void iw_lock_all(const iw_mutex_t* ms, int n) {
    vector<iw_mutex_t> sorted(ms, ms + n);
    sort(sorted.begin(), sorted.end());
    for (iw_mutex_t m : sorted) iw_lock(m);
}

// create a counting semaphore with the given initial count and return its id
iw_sem_t iw_sem_init(int count) {
    return (iw_sem_t)g_kernel->syscall(makeOp(OP_SEM_INIT, -1, -1, count));
}

// decrement s, waiting while its count is zero
void iw_sem_wait(iw_sem_t s) {
    g_kernel->syscall(makeOp(OP_SEM_WAIT, s));
}

// increment s
void iw_sem_post(iw_sem_t s) {
    g_kernel->syscall(makeOp(OP_SEM_POST, s));
}

// create a condition variable and return its id
iw_cond_t iw_cond_create(void) {
    return (iw_cond_t)g_kernel->syscall(makeOp(OP_COND_INIT));
}

// atomically release m and wait on c; after a signal, re-acquire m before returning
void iw_cond_wait(iw_cond_t c, iw_mutex_t m) {
    g_kernel->syscall(makeOp(OP_COND_WAIT, c, m));
}

// wake the longest-waiting thread on c, if any (a signal with no waiter is lost)
void iw_cond_signal(iw_cond_t c) {
    g_kernel->syscall(makeOp(OP_COND_SIGNAL, c));
}

// wake every thread waiting on c
void iw_cond_broadcast(iw_cond_t c) {
    g_kernel->syscall(makeOp(OP_COND_BROADCAST, c));
}

// per-thread seeded random number in [0, bound)
uint32_t iw_rand(uint32_t bound) {
    return (uint32_t)g_kernel->syscall(makeOp(OP_RAND, -1, -1, (int32_t)bound));
}

// per-thread logical clock: number of syscalls the calling thread has executed so far
uint64_t iw_time(void) {
    return (uint64_t)g_kernel->syscall(makeOp(OP_TIME));
}

// fail the execution (exit code 14) with msg if cond is false
void iw_check(bool cond, const char* msg) {
    if (!cond) g_kernel->failFromThread(EXIT_CHECK, strf("check failed: %s", msg));
}
