#pragma once

#include "kernel/common.h"

// ============================= EVENT LOG =============================
// one tab-separated line per executed syscall: step, tid, op, obj, result. A syscall that cannot run
// yet adds one "blocked" line and later its completion line. Never pointers or timestamps.

class EventLog {
public:
    // append one line
    void add(int step, int tid, const char* op, const string& obj, const string& result);

    // whole log as text
    const string& text() const { return buf; }

    // write the log to path; false if the file cannot be written
    bool writeTo(const string& path) const;

private:
    string buf;
};

// write text to path; false on failure
bool writeTextFile(const string& path, const string& text);

// read a whole file into text; false on failure
bool readTextFile(const string& path, string& text);
