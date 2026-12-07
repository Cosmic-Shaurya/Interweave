#include "explore/link.h"

#include <cerrno>
#include <cstdio>
#include <sys/wait.h>
#include <cstring>
#include <unistd.h>

// ============================= RAW I/O =============================

// write all bytes, retrying on EINTR; false on failure
static bool writeAll(int fd, const void* data, size_t n) {
    const char* p = (const char*)data;
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        p += w;
        n -= w;
    }
    return true;
}

// read exactly n bytes; false on EOF or error
static bool readAll(int fd, void* data, size_t n) {
    char* p = (char*)data;
    while (n > 0) {
        ssize_t r = read(fd, p, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        p += r;
        n -= r;
    }
    return true;
}

// append a plain value to a byte buffer
template <typename T>
static void put(string& out, const T& v) {
    out.append((const char*)&v, sizeof(T));
}

// ============================= CHILD SIDE =============================

// keep the prefix and the pipe ends
RemoteScheduler::RemoteScheduler(const vector<int>& prefix_choices, int read_fd, int write_fd)
    : prefix(prefix_choices), rfd(read_fd), wfd(write_fd) {}

// send buffered bytes to the parent; a dead parent ends this execution
void RemoteScheduler::flush() {
    if (out.empty()) return;
    if (!writeAll(wfd, out.data(), out.size())) _exit(EXIT_INTERNAL);
    out.clear();
}

// append every live thread's pending op to the buffer
void RemoteScheduler::putPoint(const SchedPoint& point) {
    put(out, (int32_t)point.ops.size());
    for (size_t i = 0; i < point.ops.size(); i++) {
        OpRec r;
        memset(&r, 0, sizeof(r));
        r.tid = point.ops[i].tid;
        r.enabled = point.enabled[i];
        r.op = point.ops[i].op;
        put(out, r);
    }
}

// report the scheduling point (buffered; flushed before waiting for an answer)
void RemoteScheduler::observe(const SchedPoint& point) {
    out += 'P';
    put(out, (int32_t)point.step);
    putPoint(point);
}

// prefix steps are answered locally; later steps ask the parent
int RemoteScheduler::pick(int step, const vector<PendingOp>& enabled) {
    (void)enabled;
    if (step < (int)prefix.size()) return prefix[step];
    flush();
    int32_t tid = 0;
    if (!readAll(rfd, &tid, sizeof(tid))) _exit(EXIT_INTERNAL);
    return tid;
}

// report the outcome and the final live threads
void RemoteScheduler::finished(int code, const string& finding, const SchedPoint& last) {
    out += 'E';
    put(out, (int32_t)code);
    put(out, (int32_t)finding.size());
    out += finding;
    putPoint(last);
    flush();
}

// ============================= PARENT SIDE =============================

// read a list of OpRec
static bool readOps(int fd, vector<OpRec>& ops) {
    int32_t n = 0;
    if (!readAll(fd, &n, sizeof(n)) || n < 0 || n > 4096) return false;
    ops.resize(n);
    return n == 0 || readAll(fd, ops.data(), n * sizeof(OpRec));
}

// parent side: read the next message from a child; false on EOF or a broken message
bool readMessage(int fd, ExecMessage& msg) {
    msg = ExecMessage();
    char type = 0;
    if (!readAll(fd, &type, 1)) return false;
    msg.type = type;
    if (type == 'P') {
        int32_t step = 0;
        if (!readAll(fd, &step, sizeof(step))) return false;
        msg.step = step;
        return readOps(fd, msg.ops);
    }
    if (type == 'E') {
        int32_t code = 0, len = 0;
        if (!readAll(fd, &code, sizeof(code)) || !readAll(fd, &len, sizeof(len))) return false;
        if (len < 0 || len > (1 << 20)) return false;
        msg.code = code;
        msg.finding.resize(len);
        if (len > 0 && !readAll(fd, &msg.finding[0], len)) return false;
        return readOps(fd, msg.ops);
    }
    return false;
}

// parent side: send the chosen tid for the current step
bool sendChoice(int fd, int tid) {
    int32_t v = tid;
    return writeAll(fd, &v, sizeof(v));
}

// ============================= PROCESSES =============================

// wait for a forked child and translate its status to an exit code (signals become 12)
int waitChild(int pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return EXIT_INTERNAL;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) {
        fprintf(stderr, "interweave: execution killed by signal %d\n", WTERMSIG(status));
    }
    return EXIT_INTERNAL;
}

