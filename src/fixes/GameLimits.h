#pragma once

#include "GameLimitsRules.h"

#include <string>
#include <vector>

// How full the game's fixed tables are, beside the reference handles (HandlePool.h). The game compares with none of these.
namespace fusionfixes::limits {
    // Only the tables that can be read: another mod may have replaced one.
    std::vector<Row> Read();
    // English, for the log.
    std::string Describe(const std::vector<Row>& a_rows);
    std::string Name(Table a_table);
}
