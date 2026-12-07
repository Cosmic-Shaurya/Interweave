#pragma once

// ============================= SHELL-LIKE HELPERS =============================
// small replacements for the shell, grep, sed, sort and comm calls the old scripts used, so the
// test runner, the results tables and the demo are plain C++ programs

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex.h>
#include <set>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace std;

// ---------------------------- RUNNING PROGRAMS ----------------------------

struct Result {
    int code;
    string out;
};

typedef vector<pair<string, string>> Env;    // extra environment variables for one run

inline string child_cwd;    // when set, programs started by run, runShow and runToFile start in this folder

// run a program without a shell; capture stdout (and stderr too when merge_err), return the exit code
inline Result run(const vector<string>& args, const Env& env = {}, bool merge_err = false) {
    int fds[2];
    if (pipe(fds) != 0) return {127, ""};
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], 1);
        if (merge_err) dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        if (!child_cwd.empty() && chdir(child_cwd.c_str()) != 0) _exit(127);
        for (auto& e : env) setenv(e.first.c_str(), e.second.c_str(), 1);
        vector<char*> av;
        for (auto& a : args) av.push_back((char*)a.c_str());
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    close(fds[1]);
    string out;
    char buf[4096];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0) out.append(buf, n);
    close(fds[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    return {code, out};
}

// run a program with the terminal's stdout and stderr; return the exit code
inline int runShow(const vector<string>& args, const Env& env = {}) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        if (!child_cwd.empty() && chdir(child_cwd.c_str()) != 0) _exit(127);
        for (auto& e : env) setenv(e.first.c_str(), e.second.c_str(), 1);
        vector<char*> av;
        for (auto& a : args) av.push_back((char*)a.c_str());
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

// start a program in the background with stdout and stderr in a file; wait with waitFor
inline pid_t runToFile(const vector<string>& args, const string& path) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        FILE* f = fopen(path.c_str(), "w");
        if (!f) _exit(127);
        dup2(fileno(f), 1);
        dup2(fileno(f), 2);
        vector<char*> av;
        for (auto& a : args) av.push_back((char*)a.c_str());
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    return pid;
}

// wait for a background program and return its exit code
inline int waitFor(pid_t pid) {
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

// ---------------------------- FILES AND TEXT ----------------------------

// read a whole file ("" if it does not exist)
inline string readFile(const string& path) {
    ifstream in(path, ios::binary);
    stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// write a whole file
inline void writeFile(const string& path, const string& text) {
    ofstream out(path, ios::binary);
    out << text;
}

// does the path exist
inline bool exists(const string& path) {
    return filesystem::exists(path);
}

// is the path an executable file
inline bool isExecutable(const string& path) {
    return access(path.c_str(), X_OK) == 0 && filesystem::is_regular_file(path);
}

// create a directory and its parents
inline void makeDirs(const string& path) {
    filesystem::create_directories(path);
}

// sorted list of paths dir/<prefix>*<suffix> (what a shell glob gives)
inline vector<string> globSorted(const string& dir, const string& prefix, const string& suffix) {
    vector<string> out;
    error_code ec;
    for (auto& e : filesystem::directory_iterator(dir, ec)) {
        string name = e.path().filename().string();
        if (name.size() >= prefix.size() + suffix.size() && name.compare(0, prefix.size(), prefix) == 0 &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
            out.push_back(dir + "/" + name);
    }
    sort(out.begin(), out.end());
    return out;
}

// remove files (no error if missing)
inline void removeFiles(const vector<string>& paths) {
    for (auto& p : paths) filesystem::remove(p);
}

// the text of the environment variable, or the fallback
inline string envOr(const char* name, const string& fallback) {
    const char* v = getenv(name);
    return (v && *v) ? string(v) : fallback;
}

// drop trailing newlines, like $(...) does
inline string trimEnd(string s) {
    while (!s.empty() && s.back() == '\n') s.pop_back();
    return s;
}

// split text into lines (no empty last line)
inline vector<string> splitLines(const string& s) {
    vector<string> out;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == string::npos) nl = s.size();
        out.push_back(s.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return out;
}

// join lines with a separator
inline string joinLines(const vector<string>& v, const string& sep = "\n") {
    string out;
    for (size_t i = 0; i < v.size(); i++) out += (i ? sep : "") + v[i];
    return out;
}

// split a line at every occurrence of a character
inline vector<string> splitOn(const string& s, char c) {
    vector<string> out;
    size_t pos = 0;
    while (true) {
        size_t at = s.find(c, pos);
        if (at == string::npos) {
            out.push_back(s.substr(pos));
            return out;
        }
        out.push_back(s.substr(pos, at - pos));
        pos = at + 1;
    }
}

// split a line on runs of blanks, like awk
inline vector<string> splitWords(const string& s) {
    vector<string> out;
    istringstream in(s);
    string w;
    while (in >> w) out.push_back(w);
    return out;
}

// the n-th (1-based) blank-separated word of a line, "" if missing
inline string word(const string& line, size_t n) {
    vector<string> w = splitWords(line);
    return n >= 1 && n <= w.size() ? w[n - 1] : "";
}

// ---------------------------- REGULAR EXPRESSIONS (grep -E, sed) ----------------------------

// does the line contain a match of the extended regular expression
inline bool reMatch(const string& line, const string& pat) {
    regex_t re;
    if (regcomp(&re, pat.c_str(), REG_EXTENDED | REG_NOSUB) != 0) return false;
    bool hit = regexec(&re, line.c_str(), 0, nullptr, 0) == 0;
    regfree(&re);
    return hit;
}

// does any line of the text match (grep -q)
inline bool grepQ(const string& text, const string& pat) {
    for (auto& l : splitLines(text)) if (reMatch(l, pat)) return true;
    return false;
}

// the lines that match (or do not match with invert)
inline vector<string> grepLines(const string& text, const string& pat, bool invert = false) {
    vector<string> out;
    for (auto& l : splitLines(text)) if (reMatch(l, pat) != invert) out.push_back(l);
    return out;
}

// replace the first match in a line; rep may use \1..\9 and & (the whole match); false if no match
inline bool subFirst(string& line, const string& pat, const string& rep) {
    regex_t re;
    if (regcomp(&re, pat.c_str(), REG_EXTENDED) != 0) return false;
    regmatch_t m[10];
    bool hit = regexec(&re, line.c_str(), 10, m, 0) == 0;
    if (hit) {
        string r;
        for (size_t i = 0; i < rep.size(); i++) {
            if (rep[i] == '\\' && i + 1 < rep.size() && rep[i + 1] >= '1' && rep[i + 1] <= '9') {
                int g = rep[++i] - '0';
                if (m[g].rm_so >= 0) r += line.substr(m[g].rm_so, m[g].rm_eo - m[g].rm_so);
            }
            else if (rep[i] == '&') r += line.substr(m[0].rm_so, m[0].rm_eo - m[0].rm_so);
            else r += rep[i];
        }
        line = line.substr(0, m[0].rm_so) + r + line.substr(m[0].rm_eo);
    }
    regfree(&re);
    return hit;
}

// sed 's/pat/rep/' over every line
inline string sedSub(const string& text, const string& pat, const string& rep) {
    string out;
    for (auto l : splitLines(text)) {
        subFirst(l, pat, rep);
        out += l + "\n";
    }
    return out;
}

// sed -n 's/pat/rep/p': only the lines that matched, after substitution
inline vector<string> sedP(const string& text, const string& pat, const string& rep) {
    vector<string> out;
    for (auto l : splitLines(text)) if (subFirst(l, pat, rep)) out.push_back(l);
    return out;
}

// the printed lines of sedP joined by newlines, like $(sed -n ...)
inline string sedStr(const string& text, const string& pat, const string& rep) {
    return joinLines(sedP(text, pat, rep));
}

// the value of key=<value> on a line: sed -n 's/.* key=\([chars]*\).*/\1/p'
inline string keyVal(const string& text, const string& key, const string& chars = "[0-9]") {
    return sedStr(text, ".* " + key + "=(" + chars + "*).*", "\\1");
}

// ---------------------------- SORTED SETS (sort, comm, wc -l) ----------------------------

// lines sorted
inline vector<string> sortedLines(const vector<string>& v) {
    vector<string> out = v;
    sort(out.begin(), out.end());
    return out;
}

// lines in both sorted lists (comm -12)
inline vector<string> commBoth(const vector<string>& a, const vector<string>& b) {
    vector<string> out;
    set_intersection(a.begin(), a.end(), b.begin(), b.end(), back_inserter(out));
    return out;
}

// lines only in the first sorted list (comm -23)
inline vector<string> commOnlyA(const vector<string>& a, const vector<string>& b) {
    vector<string> out;
    set_difference(a.begin(), a.end(), b.begin(), b.end(), back_inserter(out));
    return out;
}

// move a file, also across filesystems (like mv)
inline void moveFile(const string& from, const string& to) {
    filesystem::copy_file(from, to, filesystem::copy_options::overwrite_existing);
    filesystem::remove(from);
}

// the number a string starts with (0 if none)
inline long toNumber(const string& s) {
    return atol(s.c_str());
}
