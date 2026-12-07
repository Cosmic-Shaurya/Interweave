#pragma once

#include <stdint.h>
#include <stdbool.h>

// every iw_* call is a syscall into the deterministic kernel; the C linkage lets the pthread shim
// and C programs use the same entry points

#ifdef __cplusplus
extern "C" {
#endif

// ============================= TYPES =============================

typedef int iw_tid_t;                     // thread id: 0 is iw_main, then 1, 2, ... in spawn order
typedef int iw_mutex_t;                   // mutex id: 0, 1, 2, ... in creation order
typedef int iw_sem_t;                     // semaphore id, in creation order
typedef int iw_cond_t;                    // condition variable id, in creation order
typedef void (*iw_thread_fn)(void* arg);

// ============================= PROGRAM ENTRY =============================

// main thread of the program under test, written by the program and run by the kernel as thread 0
void iw_main(void);

// fixed program argument given with --prog-arg (empty string if none); same for every execution
const char* iw_arg(void);

// ============================= THREADS =============================

// start a new thread running fn(arg) and return its id
iw_tid_t iw_spawn(iw_thread_fn fn, void* arg);

// wait until thread t has finished
void iw_join(iw_tid_t t);

// give the scheduler a chance to switch to another thread
void iw_yield(void);

// ============================= MUTEXES =============================

// create a new unlocked mutex and return its id
iw_mutex_t iw_mutex_create(void);

// acquire m, waiting until it is free
void iw_lock(iw_mutex_t m);

// release m, which the calling thread must hold
void iw_unlock(iw_mutex_t m);

// acquire m and return true if it is free, otherwise return false without waiting
bool iw_trylock(iw_mutex_t m);

// acquire all n mutexes in increasing id order (a global lock order), whatever order they are given in
void iw_lock_all(const iw_mutex_t* ms, int n);

// ============================= SEMAPHORES =============================

// create a counting semaphore with the given initial count and return its id
iw_sem_t iw_sem_init(int count);

// decrement s, waiting while its count is zero
void iw_sem_wait(iw_sem_t s);

// increment s
void iw_sem_post(iw_sem_t s);

// ============================= CONDITION VARIABLES =============================

// create a condition variable and return its id
iw_cond_t iw_cond_create(void);

// atomically release m and wait on c; after a signal, re-acquire m before returning
void iw_cond_wait(iw_cond_t c, iw_mutex_t m);

// wake the longest-waiting thread on c, if any (a signal with no waiter is lost)
void iw_cond_signal(iw_cond_t c);

// wake every thread waiting on c
void iw_cond_broadcast(iw_cond_t c);

// ============================= DETERMINISTIC SOURCES =============================

// per-thread seeded random number in [0, bound); the generator is seeded from --rand-seed and the tid
uint32_t iw_rand(uint32_t bound);

// per-thread logical clock: number of syscalls the calling thread has executed so far
uint64_t iw_time(void);

// ============================= CHECKS =============================

// fail the execution (exit code 14) with msg if cond is false; used by tests and benchmarks
void iw_check(bool cond, const char* msg);

#ifdef __cplusplus
}
#endif
