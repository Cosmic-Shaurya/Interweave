#pragma once

// benchmark lists shared by the test runner and the results tables

#include "tools/sh.h"

// ============================= BENCHMARK LISTS =============================

inline vector<string> words(const string& s) {
    return splitWords(s);
}

inline const vector<string> BUGGY = words("lock_inversion_2 lock_inversion_3 bank_transfer dining_naive_2 dining_naive_3 dining_naive_4 cond_nested_monitor cond_lost_signal cond_wrong_predicate sem_zero");
inline const vector<string> CONTROLS = words("bank_transfer_fixed dining_asymmetric dining_ordered dining_waiter producer_consumer contention");
inline const vector<string> FIXED = words("lock_inversion_2_fixed lock_inversion_3_fixed bank_transfer_fixed dining_naive_2_fixed dining_naive_3_fixed dining_naive_4_fixed");
inline const vector<string> PRED_CONTROLS = words("pred_gate_lock pred_same_thread pred_join_order pred_sem_handshake");

// buggy, control and prediction-control benchmarks in table order
inline vector<string> allBench() {
    vector<string> v = BUGGY;
    v.insert(v.end(), CONTROLS.begin(), CONTROLS.end());
    v.insert(v.end(), PRED_CONTROLS.begin(), PRED_CONTROLS.end());
    return v;
}

// small variants in the brute-force set (at most 3 threads); dining_naive_4_small has 4 threads
inline vector<string> smallSet() {
    vector<string> v;
    for (auto& b : allBench()) if (b != "dining_naive_4") v.push_back(b + "_small");
    return v;
}
