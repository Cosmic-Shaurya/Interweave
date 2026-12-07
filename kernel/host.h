#pragma once

#include <pthread.h>

// ============================= HOST PRIMITIVES =============================
// the real pthread functions, looked up with dlsym(RTLD_NEXT). The kernel uses only these for its
// baton hand-off, so the LD_PRELOAD shim can interpose the public pthread_* names without the
// kernel ever calling back into itself.

struct HostApi {
    int (*create)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
    int (*detach)(pthread_t);
    int (*mutex_init)(pthread_mutex_t*, const pthread_mutexattr_t*);
    int (*mutex_lock)(pthread_mutex_t*);
    int (*mutex_unlock)(pthread_mutex_t*);
    int (*cond_init)(pthread_cond_t*, const pthread_condattr_t*);
    int (*cond_wait)(pthread_cond_t*, pthread_mutex_t*);
    int (*cond_signal)(pthread_cond_t*);
};

extern HostApi host;

// resolve the real pthread functions once (safe to call repeatedly)
void initHost();
