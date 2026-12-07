# Interweave

Finds deadlocks in pthread programs by running them on a deterministic fake OS. Needs Linux (WSL on Windows).

```
make -j2                               # build
./build/tools/check file.c             # try every thread order (exact)
./build/tools/check --bounded [N] file.c   # only orders with <= N forced switches (default 2)
./build/tools/check --predict file.c   # guess from conflicting lock orders
./build/tools/run_tests                # run the tests
./build/tools/demo                     # step-by-step demo
```

Examples to try: `bench/inversion.c`, `bench/philosophers.c`, `bench/philosophers_fixed.c`, `bench/hot_contention.c`.
