#pragma once

#include "launcher/options.h"
#include "sched/scheduler.h"
#include "sched/schedule_file.h"
#include "kernel/kernel.h"
#include "explore/link.h"

// ============================= LAUNCHER =============================
// the parent process never creates threads: every execution is a forked child that builds a
// kernel, runs the program once and leaves with an exit code.

// entry point of every program binary (called from main)
int launcherMain(int argc, char** argv);

// fork one child that runs the program once under opts with this scheduler seed; return its exit code
int runOnceForked(const Options& opts, uint64_t seed, bool record);

// build the scheduler named by opts.sched; script is used by scripted replay
Scheduler* makeScheduler(const Options& opts, uint64_t seed, const ScheduleFile* script, string& err);

// kernel configuration for one execution from the launcher options
KernelConfig kernelConfigFrom(const Options& opts, bool record);

// run the program once in this (child) process under scheduler s; never returns
[[noreturn]] void runChildWith(const KernelConfig& cfg, Scheduler* s);

// abort if the calling process has more than one thread (fork would be unsafe)
void requireSingleThreaded();

// ---------------------------- MODES ----------------------------
// each returns the process exit code

// --explore, --crosscheck and --fuzz
int exploreMain(const Options& opts);

// --predict (lock-order prediction, confirmation and fix suggestion)
int predictMain(const Options& opts);

// --trials: runs to first deadlock under random or PCT scheduling
int trialsMain(const Options& opts);
