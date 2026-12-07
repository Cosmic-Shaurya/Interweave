#include "kernel/host.h"
#include "kernel/common.h"

#include <dlfcn.h>

HostApi host = {};

// find the next definition of name after this object (libc), preferring a symbol version if given
static void* realSymbol(const char* name, const char* version) {
    void* p = nullptr;
    if (version) p = dlvsym(RTLD_NEXT, name, version);
    if (!p) p = dlsym(RTLD_NEXT, name);
    if (!p) dieWith(EXIT_INTERNAL, strf("cannot resolve real %s", name));
    return p;
}

// resolve the real pthread functions once (safe to call repeatedly)
void initHost() {
    if (host.create) return;
    // condvars have two ABI versions in glibc; the unversioned dlsym can return the old one
    const char* cv = "GLIBC_2.3.2";
    host.create = (int (*)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*))realSymbol("pthread_create", nullptr);
    host.detach = (int (*)(pthread_t))realSymbol("pthread_detach", nullptr);
    host.mutex_init = (int (*)(pthread_mutex_t*, const pthread_mutexattr_t*))realSymbol("pthread_mutex_init", nullptr);
    host.mutex_lock = (int (*)(pthread_mutex_t*))realSymbol("pthread_mutex_lock", nullptr);
    host.mutex_unlock = (int (*)(pthread_mutex_t*))realSymbol("pthread_mutex_unlock", nullptr);
    host.cond_init = (int (*)(pthread_cond_t*, const pthread_condattr_t*))realSymbol("pthread_cond_init", cv);
    host.cond_wait = (int (*)(pthread_cond_t*, pthread_mutex_t*))realSymbol("pthread_cond_wait", cv);
    host.cond_signal = (int (*)(pthread_cond_t*))realSymbol("pthread_cond_signal", cv);
}
