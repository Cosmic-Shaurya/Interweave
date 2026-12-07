#include "kernel/event_log.h"

#include <cstdio>

// append one line
void EventLog::add(int step, int tid, const char* op, const string& obj, const string& result) {
    buf += strf("%d\t%d\t%s\t%s\t%s\n", step, tid, op, obj.c_str(), result.c_str());
}

// write the log to path; false if the file cannot be written
bool EventLog::writeTo(const string& path) const {
    return writeTextFile(path, buf);
}

// write text to path; false on failure
bool writeTextFile(const string& path, const string& text) {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    size_t n = fwrite(text.data(), 1, text.size(), f);
    bool ok = n == text.size();
    if (fclose(f) != 0) ok = false;
    return ok;
}

// read a whole file into text; false on failure
bool readTextFile(const string& path, string& text) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return false;
    text.clear();
    char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) text.append(chunk, n);
    fclose(f);
    return true;
}
