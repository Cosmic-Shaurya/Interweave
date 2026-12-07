#include "sched/schedule_file.h"
#include "kernel/event_log.h"

#include <cstdlib>
#include <sstream>

// schedule as text
string formatSchedule(const ScheduleFile& s) {
    string out = "# interweave schedule file\n";
    if (!s.comment.empty()) out += "# " + s.comment + "\n";
    out += "program " + s.program + "\n";
    out += strf("seed %llu\n", (unsigned long long)s.seed);
    if (!s.prog_arg.empty()) out += "prog_arg " + s.prog_arg + "\n";

    out += "choices";
    for (int c : s.choices) out += strf(" %d", c);
    out += "\n";

    if (!s.ops.empty()) {
        out += "ops";
        for (const string& o : s.ops) out += " " + o;
        out += "\n";
    }

    out += "kernel_choices " + s.kernel_choices + "\n";
    if (!s.finding.empty()) out += "finding " + s.finding + "\n";
    return out;
}

// write a schedule file; false on failure
bool saveSchedule(const string& path, const ScheduleFile& s) {
    return writeTextFile(path, formatSchedule(s));
}

// parse a schedule file; on failure return false with a reason in err
bool loadSchedule(const string& path, ScheduleFile& out, string& err) {
    string text;
    if (!readTextFile(path, text)) {
        err = "cannot read schedule file " + path;
        return false;
    }

    out = ScheduleFile();
    istringstream lines(text);
    string line;
    int line_no = 0;
    while (getline(lines, line)) {
        line_no++;
        if (line.empty() || line[0] == '#') continue;
        size_t sp = line.find(' ');
        string key = line.substr(0, sp);
        string rest = sp == string::npos ? "" : line.substr(sp + 1);
        istringstream words(rest);

        if (key == "program") out.program = rest;
        else if (key == "seed") out.seed = strtoull(rest.c_str(), nullptr, 10);
        else if (key == "prog_arg") out.prog_arg = rest;
        else if (key == "kernel_choices") out.kernel_choices = rest;
        else if (key == "finding") out.finding = rest;
        else if (key == "choices") {
            string w;
            while (words >> w) {
                char* end = nullptr;
                long v = strtol(w.c_str(), &end, 10);
                if (*end != '\0' || v < 0) {
                    err = strf("%s:%d: bad thread id '%s'", path.c_str(), line_no, w.c_str());
                    return false;
                }
                out.choices.push_back((int)v);
            }
        }

        else if (key == "ops") {
            string w;
            while (words >> w) out.ops.push_back(w);
        }

        else {
            err = strf("%s:%d: unknown field '%s'", path.c_str(), line_no, key.c_str());
            return false;
        }
    }

    if (!out.ops.empty() && out.ops.size() != out.choices.size()) {
        err = strf("%s: %zu choices but %zu ops", path.c_str(), out.choices.size(), out.ops.size());
        return false;
    }
    if (out.kernel_choices != "fifo") {
        err = path + ": only kernel_choices fifo is supported";
        return false;
    }
    return true;
}
