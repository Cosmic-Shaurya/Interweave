// ============================= PTHREAD SHIM =============================
// LD_PRELOAD library that routes an unmodified C program's pthread calls into the Interweave
// kernel. Interposed: pthread_create/join/exit/detach, pthread_mutex_init/lock/trylock/unlock/
// destroy, pthread_cond_init/wait/signal/broadcast/destroy, sem_init/wait/post/destroy,
// sched_yield, sleep and usleep (as yields).
//
// Configuration (tool settings, read once in the constructor, never by the program):
//   FAKEOS_MODE   run | explore | replay        (unset: the shim does nothing)
//   FAKEOS_SCHED  rr | random | pct | bounded   for run (default rr)
//   FAKEOS_SEED   scheduler seed for run (default 0)
//   FAKEOS_ALGO   brute | sleep | dpor | dpor+sleep  for explore (default dpor)
//   FAKEOS_BOUND  preemption bound for explore (needs brute or sleep; default unbounded)
//   FAKEOS_SCRIPT schedule file for replay
//   FAKEOS_LOG, FAKEOS_TRACE, FAKEOS_REPORT, FAKEOS_SAVE   outputs of a run or replay
//   FAKEOS_OUT    directory for schedules found by explore (default .)
//   FAKEOS_MAX_EXECS  execution cap for explore
//
// Recursion trap: the kernel's own hand-off uses the real pthread functions through dlsym
// pointers (kernel/host.cpp), and a thread-local in_kernel flag sends any wrapper call made from
// inside the kernel straight to the real function. The kernel loop thread, the explorer parent
// and every thread before the kernel exists also pass straight through.

#include "kernel/kernel.h"
#include "kernel/host.h"
#include "explore/explorer.h"
#include "explore/summary.h"
#include "sched/scripted.h"
#include "sched/advanced.h"

#include <cerrno>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static bool shim_active = false;            // this process is an execution under the kernel
static thread_local bool in_kernel = false;

// from now on this process is an execution: wrappers route program threads to the kernel
void shimActivate() {
    shim_active = true;
}

// ============================= OBJECT IDS =============================
// pthread objects are mapped to kernel ids in first-use order (static initialisers work); raw
// addresses are never logged. Only the thread holding the baton touches these maps.

static map<const void*, int> mutex_ids;
static map<const void*, int> cond_ids;
static map<const void*, int> sem_ids;
static map<int, void*> thread_results;      // tid -> value returned by the thread function

// kernel id for a pthread mutex, created on first use
static int mutexId(const void* m) {
    auto it = mutex_ids.find(m);
    if (it != mutex_ids.end()) return it->second;
    int id = iw_mutex_create();
    // the creation was a scheduling step: another thread may have mapped this address meanwhile
    it = mutex_ids.find(m);
    if (it != mutex_ids.end()) return it->second;
    mutex_ids[m] = id;
    return id;
}

// kernel id for a pthread condvar, created on first use
static int condId(const void* c) {
    auto it = cond_ids.find(c);
    if (it != cond_ids.end()) return it->second;
    int id = iw_cond_create();
    // the creation was a scheduling step: another thread may have mapped this address meanwhile
    it = cond_ids.find(c);
    if (it != cond_ids.end()) return it->second;
    cond_ids[c] = id;
    return id;
}

// the calling thread should be handled by the kernel
static bool intercept() {
    return shim_active && !in_kernel && g_kernel && g_kernel->onProgramThread();
}

// marks the calling thread as inside the kernel for the duration of one wrapper
struct KernelScope {
    KernelScope() { in_kernel = true; }
    ~KernelScope() { in_kernel = false; }
};

// ============================= THREADS =============================

struct StartBox {
    void* (*fn)(void*);
    void* arg;
};

// body of a program thread created through pthread_create
static void threadBody(void* p) {
    StartBox box = *(StartBox*)p;
    free(p);
    void* r = box.fn(box.arg);
    thread_results[g_kernel->currentTid()] = r;     // this thread still holds the baton
}

// pthread_create -> SPAWN; the pthread_t handed back is tid + 1 (never 0)
extern "C" int pthread_create(pthread_t* t, const pthread_attr_t* attr, void* (*fn)(void*), void* arg) {
    initHost();
    if (!intercept()) return host.create(t, attr, fn, arg);
    StartBox* box = (StartBox*)malloc(sizeof(StartBox));
    box->fn = fn;
    box->arg = arg;
    KernelScope ks;
    int tid = iw_spawn(threadBody, box);
    *t = (pthread_t)(tid + 1);
    return 0;
}

// pthread_join -> JOIN
extern "C" int pthread_join(pthread_t t, void** retval) {
    static int (*real)(pthread_t, void**) = (int (*)(pthread_t, void**))dlsym(RTLD_NEXT, "pthread_join");
    if (!intercept()) return real(t, retval);
    KernelScope ks;
    int tid = (int)t - 1;
    iw_join(tid);
    if (retval) *retval = thread_results.count(tid) ? thread_results[tid] : nullptr;
    return 0;
}

// pthread_detach: kernel threads need no detaching
extern "C" int pthread_detach(pthread_t t) {
    static int (*real)(pthread_t) = (int (*)(pthread_t))dlsym(RTLD_NEXT, "pthread_detach");
    if (!intercept()) return real(t);
    return 0;
}

// pthread_exit -> EXIT of the calling thread (thread 0 included); never returns
extern "C" void pthread_exit(void* retval) {
    static void (*real)(void*) = (void (*)(void*))dlsym(RTLD_NEXT, "pthread_exit");
    if (!intercept()) {
        real(retval);
        __builtin_unreachable();
    }
    in_kernel = true;
    g_kernel->syscall(makeOp(OP_EXIT));
    for (;;) pause();
}

// sched_yield -> YIELD
extern "C" int sched_yield(void) {
    static int (*real)(void) = (int (*)(void))dlsym(RTLD_NEXT, "sched_yield");
    if (!intercept()) return real();
    KernelScope ks;
    iw_yield();
    return 0;
}

// sleep -> YIELD (time is not modelled)
extern "C" unsigned int sleep(unsigned int s) {
    static unsigned int (*real)(unsigned int) = (unsigned int (*)(unsigned int))dlsym(RTLD_NEXT, "sleep");
    if (!intercept()) return real(s);
    KernelScope ks;
    iw_yield();
    return 0;
}

// usleep -> YIELD
extern "C" int usleep(useconds_t us) {
    static int (*real)(useconds_t) = (int (*)(useconds_t))dlsym(RTLD_NEXT, "usleep");
    if (!intercept()) return real(us);
    KernelScope ks;
    iw_yield();
    return 0;
}

// ============================= MUTEXES =============================

// pthread_mutex_init -> MUTEX_INIT (a fresh id even if the address was used before)
extern "C" int pthread_mutex_init(pthread_mutex_t* m, const pthread_mutexattr_t* a) {
    initHost();
    if (!intercept()) return host.mutex_init(m, a);
    KernelScope ks;
    mutex_ids[m] = iw_mutex_create();
    return 0;
}

// pthread_mutex_destroy: forget the mapping
extern "C" int pthread_mutex_destroy(pthread_mutex_t* m) {
    static int (*real)(pthread_mutex_t*) = (int (*)(pthread_mutex_t*))dlsym(RTLD_NEXT, "pthread_mutex_destroy");
    if (!intercept()) return real(m);
    mutex_ids.erase(m);
    return 0;
}

// pthread_mutex_lock -> LOCK
extern "C" int pthread_mutex_lock(pthread_mutex_t* m) {
    initHost();
    if (!intercept()) return host.mutex_lock(m);
    KernelScope ks;
    iw_lock(mutexId(m));
    return 0;
}

// pthread_mutex_trylock -> TRYLOCK
extern "C" int pthread_mutex_trylock(pthread_mutex_t* m) {
    static int (*real)(pthread_mutex_t*) = (int (*)(pthread_mutex_t*))dlsym(RTLD_NEXT, "pthread_mutex_trylock");
    if (!intercept()) return real(m);
    KernelScope ks;
    return iw_trylock(mutexId(m)) ? 0 : EBUSY;
}

// pthread_mutex_unlock -> UNLOCK
extern "C" int pthread_mutex_unlock(pthread_mutex_t* m) {
    initHost();
    if (!intercept()) return host.mutex_unlock(m);
    KernelScope ks;
    iw_unlock(mutexId(m));
    return 0;
}

// ============================= CONDITION VARIABLES =============================

// pthread_cond_init -> COND_INIT
extern "C" int pthread_cond_init(pthread_cond_t* c, const pthread_condattr_t* a) {
    initHost();
    if (!intercept()) return host.cond_init(c, a);
    KernelScope ks;
    cond_ids[c] = iw_cond_create();
    return 0;
}

// pthread_cond_destroy: forget the mapping
extern "C" int pthread_cond_destroy(pthread_cond_t* c) {
    static int (*real)(pthread_cond_t*) = (int (*)(pthread_cond_t*))dlvsym(RTLD_NEXT, "pthread_cond_destroy", "GLIBC_2.3.2");
    if (!intercept()) return real(c);
    cond_ids.erase(c);
    return 0;
}

// pthread_cond_wait -> COND_WAIT (release, wait, re-acquire)
extern "C" int pthread_cond_wait(pthread_cond_t* c, pthread_mutex_t* m) {
    initHost();
    if (!intercept()) return host.cond_wait(c, m);
    KernelScope ks;
    int cid = condId(c);
    iw_cond_wait(cid, mutexId(m));
    return 0;
}

// pthread_cond_signal -> COND_SIGNAL
extern "C" int pthread_cond_signal(pthread_cond_t* c) {
    initHost();
    if (!intercept()) return host.cond_signal(c);
    KernelScope ks;
    iw_cond_signal(condId(c));
    return 0;
}

// pthread_cond_broadcast -> COND_BROADCAST
extern "C" int pthread_cond_broadcast(pthread_cond_t* c) {
    static int (*real)(pthread_cond_t*) = (int (*)(pthread_cond_t*))dlvsym(RTLD_NEXT, "pthread_cond_broadcast", "GLIBC_2.3.2");
    if (!intercept()) return real(c);
    KernelScope ks;
    iw_cond_broadcast(condId(c));
    return 0;
}

// ============================= SEMAPHORES =============================

// sem_init -> SEM_INIT with the initial value
extern "C" int sem_init(sem_t* s, int pshared, unsigned int value) {
    static int (*real)(sem_t*, int, unsigned int) = (int (*)(sem_t*, int, unsigned int))dlsym(RTLD_NEXT, "sem_init");
    if (!intercept()) return real(s, pshared, value);
    KernelScope ks;
    sem_ids[s] = iw_sem_init((int)value);
    return 0;
}

// sem_destroy: forget the mapping
extern "C" int sem_destroy(sem_t* s) {
    static int (*real)(sem_t*) = (int (*)(sem_t*))dlsym(RTLD_NEXT, "sem_destroy");
    if (!intercept()) return real(s);
    sem_ids.erase(s);
    return 0;
}

// kernel id of an initialised semaphore (an uninitialised one starts at 0)
static int semId(sem_t* s) {
    auto it = sem_ids.find(s);
    if (it != sem_ids.end()) return it->second;
    int id = iw_sem_init(0);
    // the creation was a scheduling step: another thread may have mapped this address meanwhile
    it = sem_ids.find(s);
    if (it != sem_ids.end()) return it->second;
    sem_ids[s] = id;
    return id;
}

// sem_wait -> SEM_WAIT
extern "C" int sem_wait(sem_t* s) {
    static int (*real)(sem_t*) = (int (*)(sem_t*))dlsym(RTLD_NEXT, "sem_wait");
    if (!intercept()) return real(s);
    KernelScope ks;
    iw_sem_wait(semId(s));
    return 0;
}

// sem_post -> SEM_POST
extern "C" int sem_post(sem_t* s) {
    static int (*real)(sem_t*) = (int (*)(sem_t*))dlsym(RTLD_NEXT, "sem_post");
    if (!intercept()) return real(s);
    KernelScope ks;
    iw_sem_post(semId(s));
    return 0;
}
