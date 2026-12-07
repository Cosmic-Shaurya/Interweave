#pragma once

#include "explore/explorer.h"

// ============================= EXPLORATION OUTPUT =============================

// one machine-readable summary line
string summaryLine(const string& program, const ExploreConfig& ec, const ExploreStats& s);

// print the summary, each finding and an honest one-line conclusion; prefix + schedule path +
// suffix is the command that replays a finding
void printExploration(const string& program, const string& replay_prefix, const string& replay_suffix,
                      const ExploreConfig& ec, const ExploreStats& s);
