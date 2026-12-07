#include "analyze/fix.h"

#include <algorithm>
#include <set>

typedef pair<int, int> Pair;

// Kahn's algorithm on the edge pairs; lowest id first among ready nodes. false if a cycle remains
static bool kahn(int n, const vector<Pair>& pairs, vector<int>& order) {
    vector<int> indeg(n, 0);
    for (const Pair& p : pairs) indeg[p.second]++;
    set<int> ready;
    for (int m = 0; m < n; m++) {
        if (indeg[m] == 0) ready.insert(m);
    }
    order.clear();
    while (!ready.empty()) {
        int m = *ready.begin();
        ready.erase(ready.begin());
        order.push_back(m);
        for (const Pair& p : pairs) {
            if (p.first == m && --indeg[p.second] == 0) ready.insert(p.second);
        }
    }
    return (int)order.size() == n;
}

// next k-subset of {0..n-1} in lexicographic order; false after the last one
static bool nextSubset(vector<int>& idx, int n) {
    int k = idx.size();
    for (int i = k - 1; i >= 0; i--) {
        if (idx[i] < n - k + i) {
            idx[i]++;
            for (int j = i + 1; j < k; j++) idx[j] = idx[j - 1] + 1;
            return true;
        }
    }
    return false;
}

// compute the order and the suggested edits
FixSuggestion suggestFix(const LockGraph& g) {
    FixSuggestion fx;
    set<Pair> uniq;
    for (const LockEdge& e : g.edges) uniq.insert({e.from, e.to});
    vector<Pair> pairs(uniq.begin(), uniq.end());

    if (kahn(g.mutexes, pairs, fx.order)) {
        fx.found = true;
        string rank;
        for (int m : fx.order) rank += strf("%s%d", rank.empty() ? "" : ",", m);
        fx.lines.push_back("lock-order graph is acyclic: keep acquiring in this order (check with --lockdep " + rank + ")");
        return fx;
    }
    fx.acyclic = false;

    // smallest edge set whose removal leaves an acyclic graph; among equal sizes, fewest instances,
    // then prefer removing edges that go against id order (so the result is close to id order)
    vector<int> best;
    int best_cost = -1;
    for (int k = 1; k <= 3 && k <= (int)pairs.size() && best.empty(); k++) {
        vector<int> idx(k);
        for (int i = 0; i < k; i++) idx[i] = i;
        do {
            vector<Pair> rest;
            for (int i = 0; i < (int)pairs.size(); i++) {
                if (find(idx.begin(), idx.end(), i) == idx.end()) rest.push_back(pairs[i]);
            }
            vector<int> order;
            if (!kahn(g.mutexes, rest, order)) continue;
            int cost = 0;
            for (int i : idx) {
                for (const LockEdge& e : g.edges) {
                    if (e.from == pairs[i].first && e.to == pairs[i].second) cost += 2;
                }
                if (pairs[i].first < pairs[i].second) cost++;     // removing an id-ordered edge
            }
            if (best_cost < 0 || cost < best_cost) {
                best = idx;
                best_cost = cost;
                fx.order = order;
            }
        } while (nextSubset(idx, pairs.size()));
    }
    if (best.empty()) {
        fx.lines.push_back("no global order found by removing up to 3 edges; consider a gate lock");
        return fx;
    }
    fx.found = true;

    string order_s, rank_s;
    for (int m : fx.order) {
        order_s += strf("%sm%d", order_s.empty() ? "" : " < ", m);
        rank_s += strf("%s%d", rank_s.empty() ? "" : ",", m);
    }
    for (int i : best) {
        for (const LockEdge& e : g.edges) {
            if (e.from == pairs[i].first && e.to == pairs[i].second) {
                fx.removed.push_back(e);
                if (e.after_rand) fx.data_dependent = true;
            }
        }
    }

    // suggestions, most preferred first
    fx.lines.push_back("global lock order: " + order_s + " (check it with --lockdep " + rank_s + ")");
    for (const LockEdge& e : fx.removed) {
        string held;
        for (int h : e.held) held += strf("%sm%d", held.empty() ? "" : ",", h);
        fx.lines.push_back(strf("violating acquisition: thread t%d takes m%d while holding {%s} (step %d of a clean run)",
                                e.tid, e.to, held.c_str(), e.step));
    }
    const LockEdge& e = fx.removed[0];
    if (is_sorted(fx.order.begin(), fx.order.end())) {
        // the order is id order, which is what iw_lock_all uses
        fx.lines.push_back(strf("1. acquire in the global order: in t%d take m%d before m%d, e.g. replace\n"
                                "       iw_lock(m%d); iw_lock(m%d);   with   iw_mutex_t ms[] = {m%d, m%d}; iw_lock_all(ms, 2);",
                                e.tid, e.to, e.from, e.from, e.to, e.from, e.to));
    }

    else {
        fx.lines.push_back(strf("1. acquire in the global order: in t%d take m%d before m%d, i.e. replace\n"
                                "       iw_lock(m%d); iw_lock(m%d);   with   iw_lock(m%d); iw_lock(m%d);",
                                e.tid, e.to, e.from, e.from, e.to, e.to, e.from));
    }
    if (fx.data_dependent) {
        fx.lines.push_back("   the order is data-dependent (locks chosen after iw_rand): order by id at run time,\n"
                           "       first = min(a, b); second = max(a, b); iw_lock(first); iw_lock(second);");
    }
    fx.lines.push_back("2. gate lock: take one extra lock around every region that holds two of these locks (serializes them)");
    fx.lines.push_back(strf("3. merge the locks m%d and m%d into one", e.from, e.to));
    fx.lines.push_back(strf("4. iw_trylock(m%d) while holding m%d; on failure unlock m%d and retry (can livelock)", e.to,
                            e.from, e.from));
    return fx;
}
