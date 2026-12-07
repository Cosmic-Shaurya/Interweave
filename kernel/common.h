#pragma once

#include <cstdint>
#include <string>
#include <vector>

using namespace std;

// ============================= EXIT CODES =============================
// shared by the kernel (child process), the launcher and the explorer

#define EXIT_FINISHED   0     // every thread finished
#define EXIT_DEADLOCK   10    // no thread enabled while some are unfinished
#define EXIT_DIVERGENCE 11    // replay did not follow its schedule file
#define EXIT_INTERNAL   12    // kernel bug, misuse of the API or bad arguments
#define EXIT_PRUNED     13    // explorer abandoned the run (every enabled thread asleep)
#define EXIT_CHECK      14    // an iw_check in the program failed

// printf-style formatting into a std::string
string strf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// print a message to stderr and leave the current process with the given code (no cleanup)
[[noreturn]] void dieWith(int code, const string& msg);
