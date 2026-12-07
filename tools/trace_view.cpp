// ============================= TRACE VIEW =============================
// per-thread timeline of an event log: one row per log line, one column per thread, blocked
// operations marked, lock owners after each step, and the final wait-for cycle highlighted.
// usage: trace_view <event.log> [--width N]

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

struct Event {
    int step;
    int tid;
    string op;
    string obj;
    string result;
};

// numeric id after a letter in an object like "m3" or "c0,m1"
static int idAfter(const string& obj, char letter) {
    size_t p = obj.find(letter);
    return p == string::npos ? -1 : atoi(obj.c_str() + p + 1);
}

// text cut or padded to exactly w characters
static string fit(const string& s, size_t w) {
    if (s.size() > w) return s.substr(0, w - 1) + "~";
    return s + string(w - s.size(), ' ');
}

// read the log, print the timeline and the final state
int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: trace_view <event.log> [--width N]\n");
        return 12;
    }
    size_t width = 22;
    for (int i = 2; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--width") == 0) width = atoi(argv[i + 1]);
    }
    ifstream in(argv[1]);
    if (!in) {
        fprintf(stderr, "trace_view: cannot read %s\n", argv[1]);
        return 12;
    }

    vector<Event> events;
    int threads = 0;
    string line;
    while (getline(in, line)) {
        istringstream f(line);
        Event e;
        string step, tid;
        if (!getline(f, step, '\t') || !getline(f, tid, '\t') || !getline(f, e.op, '\t') ||
            !getline(f, e.obj, '\t') || !getline(f, e.result)) continue;
        e.step = atoi(step.c_str());
        e.tid = atoi(tid.c_str());
        threads = max(threads, e.tid + 1);
        events.push_back(e);
    }

    // ---------------------------- TIMELINE ----------------------------
    map<int, int> owner;                // mutex -> tid
    map<int, string> waiting;           // tid -> what it is blocked on (cleared when it runs)
    set<int> finished;
    string header = " step |";
    for (int t = 0; t < threads; t++) header += " " + fit("t" + to_string(t), width) + "|";
    header += " lock owners after the step";
    printf("%s\n%s\n", header.c_str(), string(header.size(), '-').c_str());

    for (const Event& e : events) {
        bool blocked = e.result == "blocked";
        string cell = e.op + " " + (e.obj == "-" ? "" : e.obj);
        if (blocked) cell = "[" + cell + "] BLOCKED";
        else if (e.result != "ok") cell += " -> " + e.result;

        if (blocked) {
            waiting[e.tid] = e.op == "COND_WAIT" ? "signal on c" + to_string(idAfter(e.obj, 'c')) : e.op + " " + e.obj;
        }

        else {
            waiting.erase(e.tid);
            int m = idAfter(e.obj, 'm');
            if (e.op == "LOCK" || (e.op == "TRYLOCK" && e.result == "ok")) owner[m] = e.tid;
            if (e.op == "UNLOCK" || (e.op == "COND_WAIT" && e.result == "wait")) owner.erase(m);
            if (e.op == "COND_WAIT" && e.result == "wait") waiting[e.tid] = "signal on c" + to_string(idAfter(e.obj, 'c'));
            if (e.op == "EXIT") finished.insert(e.tid);
        }

        char buf[16];
        snprintf(buf, sizeof(buf), "%5d |", e.step);
        string row = buf;
        for (int t = 0; t < threads; t++) row += " " + fit(t == e.tid ? cell : "", width) + "|";
        string owners;
        for (auto& kv : owner) owners += " m" + to_string(kv.first) + "=t" + to_string(kv.second);
        printf("%s%s\n", row.c_str(), owners.c_str());
    }

    // ---------------------------- FINAL STATE ----------------------------
    printf("\nfinal state:\n");
    map<int, int> waits_for;            // wait-for edges: tid -> owner of the lock it wants
    for (int t = 0; t < threads; t++) {
        if (finished.count(t)) {
            printf("  t%d finished\n", t);
            continue;
        }
        string held;
        for (auto& kv : owner) {
            if (kv.second == t) held += (held.empty() ? "m" : ", m") + to_string(kv.first);
        }
        auto w = waiting.find(t);
        string what = w == waiting.end() ? "running" : "waits " + w->second;
        if (w != waiting.end() && w->second.compare(0, 4, "LOCK") == 0) {
            int m = idAfter(w->second, 'm');
            if (owner.count(m)) {
                waits_for[t] = owner[m];
                what += " (held by t" + to_string(owner[m]) + ")";
            }
        }
        if (w != waiting.end() && w->second.compare(0, 4, "JOIN") == 0) {
            int target = idAfter(w->second, 't');
            if (!finished.count(target)) waits_for[t] = target;
        }
        printf("  t%d holds {%s}, %s\n", t, held.c_str(), what.c_str());
    }

    // follow single wait-for pointers from each thread to find a cycle
    for (auto& start : waits_for) {
        vector<int> path;
        int cur = start.first;
        while (waits_for.count(cur) && find(path.begin(), path.end(), cur) == path.end()) {
            path.push_back(cur);
            cur = waits_for[cur];
        }
        auto it = find(path.begin(), path.end(), cur);
        if (it == path.end()) continue;
        printf("\n>>> wait-for cycle:");
        for (auto p = it; p != path.end(); ++p) printf(" t%d ->", *p);
        printf(" t%d   each thread holds the lock the next one wants: DEADLOCK\n", cur);
        return 0;
    }
    if (finished.size() < (size_t)threads) printf("\nno lock cycle: threads are stuck on a condvar, semaphore or join\n");
    return 0;
}
