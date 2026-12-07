// ============================= FAKEOS_RUN =============================
// launcher front end with the contract's interface: fakeos_run --prog <bin> [launcher options...]
// Every program binary already contains the launcher, so this only execs it with the options.

#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <vector>

using namespace std;

// find --prog, then exec that binary with every other argument
int main(int argc, char** argv) {
    const char* prog = nullptr;
    vector<char*> args;
    args.push_back(nullptr);    // argv[0], filled with the program path below
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--prog") == 0 && i + 1 < argc) {
            prog = argv[++i];
            continue;
        }
        args.push_back(argv[i]);
    }
    if (!prog) {
        fprintf(stderr, "usage: fakeos_run --prog <bin> --sched rr|random|scripted|pct|bounded [--seed N] "
                        "[--script f] [--log f] [--trace f] [--report f] [other launcher options]\n");
        return 12;
    }
    args[0] = (char*)prog;
    args.push_back(nullptr);
    execv(prog, args.data());
    perror("fakeos_run: exec");
    return 12;
}
