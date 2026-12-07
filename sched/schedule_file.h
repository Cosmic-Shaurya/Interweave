#pragma once

#include "kernel/common.h"

// ============================= SCHEDULE FILE =============================
// plain text, one "key value..." line per field:
//   program  <name>             seed  <rand seed>          prog_arg <text> (optional)
//   choices  <tid> <tid> ...    ops   <tid:OP:obj> ...     (ops optional, used for validation)
//   kernel_choices fifo         finding finished | deadlock <signature> | check_failed

struct ScheduleFile {
    string program;
    uint64_t seed = 0;
    string prog_arg;
    vector<int> choices;
    vector<string> ops;
    string kernel_choices = "fifo";
    string finding;
    string comment;                 // written as a leading "# ..." line, ignored on load
};

// schedule as text
string formatSchedule(const ScheduleFile& s);

// write a schedule file; false on failure
bool saveSchedule(const string& path, const ScheduleFile& s);

// parse a schedule file; on failure return false with a reason in err
bool loadSchedule(const string& path, ScheduleFile& out, string& err);
