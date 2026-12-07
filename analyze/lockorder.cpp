#include "analyze/lockorder.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <sstream>

// ============================= READING LOGS =============================

// componentwise max of b into a
static void mergeClock(vector<int>& a, const vector<int>& b) {
    if (a.size() < b.size()) a.resize(b.size(), 0);
    for (size_t i = 0; i < b.size(); i++) a[i] = max(a[i], b[i]);
}

// numeric id from "m3" / "t2" / "c0,m1" (the part after the given prefix letter)
static int idAfter(const string& obj, char letter) {
    size_t p = obj.find(letter);
    if (p == string::npos) return -1;
    return atoi(obj.c_str() + p + 1);
}

// add the acquisitions of one event log to the graph
void addLogToGraph(LockGraph& g, const string& log_text) {
    int run = g.runs++;
    g.lifetimes.push_back(map<int, Lifetime>());
    map<int, Lifetime>& life = g.lifetimes.back();
    map<int, vector<int>> held;         // tid -> held mutexes
    map<int, bool> drew_rand;
    map<int, vector<int>> clock;        // spawn/join-only vector clocks per thread
    set<string> seen;
    for (const LockEdge& e : g.edges) {
        string key = strf("%d>%d@%d:", e.from, e.to, e.tid);
        for (int h : e.held) key += strf("%d,", h);
        seen.insert(key);
    }

    istringstream lines(log_text);
    string line;
    while (getline(lines, line)) {
        istringstream f(line);
        string step_s, tid_s, op, obj, result;
        if (!getline(f, step_s, '\t') || !getline(f, tid_s, '\t') || !getline(f, op, '\t') ||
            !getline(f, obj, '\t') || !getline(f, result)) continue;
        if (result == "blocked") continue;
        int step = atoi(step_s.c_str());
        int tid = atoi(tid_s.c_str());
        vector<int>& c = clock[tid];
        if ((int)c.size() <= tid) c.resize(tid + 1, 0);
        c[tid]++;

        if (op == "LOCK") {
            int m = idAfter(obj, 'm');
            g.mutexes = max(g.mutexes, m + 1);
            vector<int> h = held[tid];
            sort(h.begin(), h.end());
            for (int from : held[tid]) {
                LockEdge e;
                e.from = from;
                e.to = m;
                e.tid = tid;
                e.held = h;
                e.step = step;
                e.run = run;
                e.after_rand = drew_rand[tid];
                string key = strf("%d>%d@%d:", e.from, e.to, e.tid);
                for (int x : e.held) key += strf("%d,", x);
                if (seen.insert(key).second) g.edges.push_back(e);
            }
            held[tid].push_back(m);
        }

        else if (op == "TRYLOCK" && result == "ok") {
            int m = idAfter(obj, 'm');
            g.mutexes = max(g.mutexes, m + 1);
            held[tid].push_back(m);
        }

        else if (op == "UNLOCK" || (op == "COND_WAIT" && result == "wait")) {
            int m = idAfter(obj, 'm');
            vector<int>& h = held[tid];
            h.erase(remove(h.begin(), h.end(), m), h.end());
        }

        else if (op == "RAND") {
            drew_rand[tid] = true;
        }

        else if (op == "SPAWN") {
            int child = idAfter(obj, 't');
            clock[child] = c;
            life[child].start = c;
        }

        else if (op == "JOIN") {
            int target = idAfter(obj, 't');
            if (life.count(target)) mergeClock(c, life[target].end);
        }

        else if (op == "EXIT") {
            life[tid].end = c;
        }
    }
}

// ============================= FILTERS =============================

// parse "threads,gate,lifetime" or "none"
CycleFilters parseFilters(const string& spec) {
    CycleFilters f;
    f.threads = spec.find("threads") != string::npos;
    f.gate = spec.find("gate") != string::npos;
    f.lifetime = spec.find("lifetime") != string::npos;
    return f;
}

// a <= b componentwise (a happens before or equals b); empty clocks are never ordered
static bool clockLe(const vector<int>& a, const vector<int>& b) {
    if (a.empty() || b.empty()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        int bi = i < b.size() ? b[i] : 0;
        if (a[i] > bi) return false;
    }
    return true;
}

// the witness edges pass every enabled filter
static bool passes(const LockGraph& g, const vector<LockEdge>& es, const CycleFilters& f) {
    if (f.threads) {
        set<int> tids;
        for (const LockEdge& e : es) tids.insert(e.tid);
        if (tids.size() != es.size()) return false;     // one thread cannot deadlock with itself
    }
    if (f.gate) {
        // a lock other than the cycle's own that every edge's thread holds: the cycle cannot form
        set<int> cycle_locks;
        for (const LockEdge& e : es) cycle_locks.insert(e.from);
        for (int gl : es[0].held) {
            if (cycle_locks.count(gl)) continue;
            bool everywhere = true;
            for (const LockEdge& e : es) {
                if (find(e.held.begin(), e.held.end(), gl) == e.held.end()) everywhere = false;
            }
            if (everywhere) return false;
        }
    }
    if (f.lifetime) {
        // two edge threads whose lifetimes are ordered by spawn/join can never run at the same time
        for (size_t i = 0; i < es.size(); i++) {
            for (size_t j = 0; j < es.size(); j++) {
                if (i == j || es[i].tid == es[j].tid) continue;
                const map<int, Lifetime>& life = g.lifetimes[es[i].run];
                auto a = life.find(es[i].tid), b = life.find(es[j].tid);
                if (a == life.end() || b == life.end()) continue;
                if (clockLe(a->second.end, b->second.start)) return false;
            }
        }
    }
    return true;
}

// ============================= CYCLES =============================

// try every witness choice for the node cycle; keep the first that passes the filters
static bool pickWitness(const LockGraph& g, const vector<int>& nodes, const CycleFilters& f, size_t hop,
                        vector<LockEdge>& chosen) {
    if (hop == nodes.size()) return passes(g, chosen, f);
    int from = nodes[hop], to = nodes[(hop + 1) % nodes.size()];
    for (const LockEdge& e : g.edges) {
        if (e.from != from || e.to != to) continue;
        chosen.push_back(e);
        if (pickWitness(g, nodes, f, hop + 1, chosen)) return true;
        chosen.pop_back();
    }
    return false;
}

// extend a path of distinct mutexes, all greater than its first, looking for a way back to the first
static void extendPath(const LockGraph& g, const CycleFilters& f, vector<int>& path, vector<LockCycle>& out) {
    int last = path.back();
    set<int> next;
    for (const LockEdge& e : g.edges) {
        if (e.from == last) next.insert(e.to);
    }
    for (int m : next) {
        if (m == path[0] && path.size() >= 2) {
            vector<LockEdge> chosen;
            if (pickWitness(g, path, f, 0, chosen)) {
                LockCycle c;
                c.nodes = path;
                c.edges = chosen;
                out.push_back(c);
            }
            continue;
        }
        if (m <= path[0] || path.size() >= 4 || find(path.begin(), path.end(), m) != path.end()) continue;
        path.push_back(m);
        extendPath(g, f, path, out);
        path.pop_back();
    }
}

// elementary cycles of length 2..4 with at least one witness passing the filters (one per node cycle)
vector<LockCycle> findCycles(const LockGraph& g, const CycleFilters& f) {
    vector<LockCycle> out;
    for (int s = 0; s < g.mutexes; s++) {
        vector<int> path = {s};
        extendPath(g, f, path, out);
    }
    return out;
}

// "m0->m1->m0"
string cycleName(const LockCycle& c) {
    string s;
    for (int m : c.nodes) s += strf("m%d->", m);
    return s + strf("m%d", c.nodes[0]);
}

// "t1:m0>m1@5" for each edge
string cycleEdges(const LockCycle& c) {
    string s;
    for (const LockEdge& e : c.edges) s += strf("%st%d:m%d>m%d@%d", s.empty() ? "" : " ", e.tid, e.from, e.to, e.step);
    return s;
}
