#include "kernel/op.h"

#include <cstdarg>
#include <cstdio>
#include <unistd.h>

// ============================= HELPERS =============================

// printf-style formatting into a std::string
string strf(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < (int)sizeof(buf)) return string(buf, n < 0 ? 0 : n);

    string big(n + 1, '\0');
    va_start(ap, fmt);
    vsnprintf(&big[0], n + 1, fmt, ap);
    va_end(ap);
    big.resize(n);
    return big;
}

// print a message to stderr and leave the current process with the given code (no cleanup)
void dieWith(int code, const string& msg) {
    string line = "interweave: " + msg + "\n";
    ssize_t ignored = write(2, line.data(), line.size());
    (void)ignored;
    _exit(code);
}

// ============================= OPERATIONS =============================

static const char* OP_NAMES[OP_KIND_COUNT] = {
    "SPAWN", "JOIN", "LOCK", "TRYLOCK", "UNLOCK",
    "MUTEX_INIT", "SEM_INIT", "SEM_WAIT", "SEM_POST",
    "COND_INIT", "COND_WAIT", "COND_SIGNAL", "COND_BROADCAST",
    "YIELD", "RAND", "TIME", "EXIT"
};

// an op with no objects
Op makeOp(uint8_t kind, int32_t obj, int32_t obj2, int32_t arg) {
    Op op;
    op.kind = kind;
    op.phase = PHASE_NONE;
    op.obj = obj;
    op.obj2 = obj2;
    op.arg = arg;
    return op;
}

// name used in logs and schedule files, e.g. "LOCK"
const char* opName(uint8_t kind) {
    if (kind >= OP_KIND_COUNT) return "?";
    return OP_NAMES[kind];
}

// object column of a log line, e.g. "m1", "c0,m2", "t3" or "-"
string opObject(const Op& op) {
    switch (op.kind) {
        case OP_SPAWN:
        case OP_JOIN:
            return strf("t%d", op.obj);
        case OP_LOCK:
        case OP_TRYLOCK:
        case OP_UNLOCK:
        case OP_MUTEX_INIT:
            return strf("m%d", op.obj);
        case OP_SEM_INIT:
        case OP_SEM_WAIT:
        case OP_SEM_POST:
            return strf("s%d", op.obj);
        case OP_COND_INIT:
        case OP_COND_SIGNAL:
        case OP_COND_BROADCAST:
            return strf("c%d", op.obj);
        case OP_COND_WAIT:
            return strf("c%d,m%d", op.obj, op.obj2);
        default:
            return "-";
    }
}

// "tid:OP:obj" as used in traces and schedule files
string opString(int tid, const Op& op) {
    return strf("%d:%s:%s", tid, opName(op.kind), opObject(op).c_str());
}

// two ops are the same pending operation (kind, phase and objects)
bool sameOp(const Op& a, const Op& b) {
    return a.kind == b.kind && a.phase == b.phase && a.obj == b.obj && a.obj2 == b.obj2 && a.arg == b.arg;
}
