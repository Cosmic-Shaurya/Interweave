#include "launcher/explore_main.h"
#include "launcher/launcher.h"
#include "sched/scheduler.h"

#include <algorithm>
#include <cstdio>

// ============================= FUZZER =============================
// random small lock programs (2-3 threads, 2-3 mutexes, random lock/unlock/trylock structure),
// run through the same kernel by the fuzz_prog interpreter; brute force is the reference and the
// signature sets of sleep sets, DPOR and DPOR+sleep must equal it on every program.

// random program spec "M<n>;ops|ops|..." (format in tests/progs/fuzz_prog.cpp)
static string fuzzSpec(uint64_t& rng) {
    int threads = 2 + randBelow(rng, 2);
    int mutexes = 2 + randBelow(rng, 2);
    int max_acquire = threads == 2 ? 3 : 2;     // keeps brute force small enough to finish
    string spec = strf("M%d;", mutexes);
    for (int t = 0; t < threads; t++) {
        if (t) spec += "|";
        vector<int> held;
        int acquired = 0;
        string ops;
        int steps = threads == 2 ? 2 + randBelow(rng, 4) : 2 + randBelow(rng, 2);
        for (int s = 0; s < steps; s++) {
            uint32_t r = randBelow(rng, 10);
            bool can_lock = acquired < max_acquire && (int)held.size() < mutexes;
            if (can_lock && (held.empty() || r < 6)) {
                int m;
                do m = randBelow(rng, mutexes);
                while (find(held.begin(), held.end(), m) != held.end());
                ops += strf("%s%c%d", ops.empty() ? "" : ",", randBelow(rng, 5) == 0 ? 'T' : 'L', m);
                held.push_back(m);
                acquired++;
            }

            else if (!held.empty() && r < 9) {
                int i = randBelow(rng, held.size());
                ops += strf("%sU%d", ops.empty() ? "" : ",", held[i]);
                held.erase(held.begin() + i);
            }

            else {
                ops += ops.empty() ? "Y" : ",Y";
            }
        }
        while (!held.empty()) {
            int i = randBelow(rng, held.size());
            ops += strf("%sU%d", ops.empty() ? "" : ",", held[i]);
            held.erase(held.begin() + i);
        }
        spec += ops;
    }
    return spec;
}

// --fuzz N: programs --fuzz-first .. +N-1 of --fuzz-seed, each mode compared against brute force
int fuzzMain(const Options& opts) {
    const char* modes[] = {"brute", "sleep", "dpor", "dpor+sleep"};
    long total[4] = {0, 0, 0, 0};
    int same = 0, differ = 0, skipped = 0, with_deadlock = 0;
    double t0 = nowSeconds();

    for (int i = opts.fuzz_first; i < opts.fuzz_first + opts.fuzz; i++) {
        // program i depends only on (seed, i), so ranges can run separately and be merged
        uint64_t rng = opts.fuzz_seed * 0x9E3779B97F4A7C15ull + (uint64_t)i;
        splitmix64(rng);
        string spec = fuzzSpec(rng);
        Options o = opts;
        o.prog_arg = spec;
        o.out_dir = "";
        set<string> ref;
        long execs[4] = {0, 0, 0, 0};
        bool ok = true, complete = true;
        string why;
        for (int m = 0; m < 4; m++) {
            ExploreConfig ec = exploreConfigFrom(o, modes[m], -1);
            ec.out_dir = "";
            ExploreStats s = exploreWithForks(o, ec);
            execs[m] = s.executions;
            if (!s.error.empty()) {
                printf("fuzz %d spec=%s mode=%s ERROR %s\n", i, spec.c_str(), modes[m], s.error.c_str());
                return EXIT_INTERNAL;
            }
            if (!s.complete) complete = false;
            set<string> got = findingSet(s);
            if (m == 0) ref = got;
            else if (got != ref) {
                ok = false;
                why += strf(" %s:%zu-vs-brute:%zu", modes[m], got.size(), ref.size());
            }
        }
        if (!complete) {
            skipped++;
            printf("fuzz %d spec=%s skipped (a search hit its cap)\n", i, spec.c_str());
            continue;
        }
        for (int m = 0; m < 4; m++) total[m] += execs[m];
        if (!ref.empty()) with_deadlock++;
        if (ok) same++;
        else differ++;
        printf("fuzz %d spec=%s brute=%ld sleep=%ld dpor=%ld dpor+sleep=%ld signatures=%zu same=%s%s\n", i,
               spec.c_str(), execs[0], execs[1], execs[2], execs[3], ref.size(), ok ? "yes" : "NO", why.c_str());
        fflush(stdout);
    }
    printf("fuzzsummary programs=%d compared=%d same=%d differ=%d skipped=%d with_deadlock=%d "
           "brute_execs=%ld sleep_execs=%ld dpor_execs=%ld dpor_sleep_execs=%ld time_s=%.1f\n",
           opts.fuzz, same + differ, same, differ, skipped, with_deadlock, total[0], total[1], total[2], total[3],
           nowSeconds() - t0);
    return differ ? 1 : 0;
}
