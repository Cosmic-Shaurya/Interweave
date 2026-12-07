#include "interweave.h"

#include <cstdlib>
#include <cstring>

// ============================= FUZZED PROGRAM INTERPRETER =============================
// runs a random small program given as a fixed argument (--prog-arg), the same for every
// execution: "M<mutexes>;<thread 0 ops>|<thread 1 ops>|..." with ops separated by commas:
//   L<m> lock   U<m> unlock   T<m> trylock   Y yield
// Thread 0 is iw_main: it spawns the other threads first, then runs its own ops. An unlock of a
// mutex the thread does not hold (its trylock failed) is skipped; held mutexes are released at
// the end. The generator lives in launcher/fuzz_main.cpp.

#define MAX_THREADS 4
#define MAX_OPS 16
#define MAX_MUTEXES 4

struct ThreadProg {
    char kind[MAX_OPS];
    int obj[MAX_OPS];
    int n = 0;
};

static ThreadProg progs[MAX_THREADS];
static int thread_count = 0;
static iw_mutex_t mutexes[MAX_MUTEXES];

// parse the spec into per-thread op lists
static void parse(const char* spec, int& mutex_count) {
    iw_check(spec[0] == 'M', "fuzz spec must start with M<n>;");
    mutex_count = atoi(spec + 1);
    iw_check(mutex_count > 0 && mutex_count <= MAX_MUTEXES, "fuzz spec: 1-4 mutexes");
    const char* p = strchr(spec, ';');
    iw_check(p != nullptr, "fuzz spec: missing ';'");
    p++;
    thread_count = 1;
    while (*p) {
        if (*p == '|') {
            thread_count++;
            iw_check(thread_count <= MAX_THREADS, "fuzz spec: at most 4 threads");
            p++;
            continue;
        }
        if (*p == ',') {
            p++;
            continue;
        }
        ThreadProg& t = progs[thread_count - 1];
        iw_check(t.n < MAX_OPS, "fuzz spec: too many ops");
        t.kind[t.n] = *p++;
        t.obj[t.n] = (*p >= '0' && *p <= '9') ? *p++ - '0' : -1;
        t.n++;
    }
}

// run thread i's op list
static void runThread(void* arg) {
    ThreadProg& t = progs[(long)arg];
    bool held[MAX_MUTEXES] = {false, false, false, false};
    for (int i = 0; i < t.n; i++) {
        int m = t.obj[i];
        switch (t.kind[i]) {
            case 'L':
                if (!held[m]) {
                    iw_lock(mutexes[m]);
                    held[m] = true;
                }
                break;
            case 'T':
                if (!held[m]) held[m] = iw_trylock(mutexes[m]);
                break;
            case 'U':
                if (held[m]) {
                    iw_unlock(mutexes[m]);
                    held[m] = false;
                }
                break;
            default:
                iw_yield();
                break;
        }
    }
    for (int m = 0; m < MAX_MUTEXES; m++) {
        if (held[m]) iw_unlock(mutexes[m]);
    }
}

// create the mutexes, spawn threads 1.., then run thread 0's ops
void iw_main() {
    int mutex_count = 0;
    parse(iw_arg(), mutex_count);
    for (int m = 0; m < mutex_count; m++) mutexes[m] = iw_mutex_create();
    for (int t = 1; t < thread_count; t++) iw_spawn(runThread, (void*)(long)t);
    runThread((void*)0L);
}
