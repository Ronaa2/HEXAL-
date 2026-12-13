#pragma once

#include "ir/ir.hpp"

namespace hexal {

struct OptStats {
    int foldedConstants = 0;
    int simplifiedOps = 0;
    int removedUnreachable = 0;
    int removedDeadInsts = 0;
    int removedRedundantJmps = 0;
    int propagatedCopies = 0;
    int inlinedCalls = 0;
    int eliminatedCSE = 0;
    int eliminatedAllocs = 0;
};

// Runs HEXAL IR optimization passes (level 0 = none, level >= 1 = full passes).
OptStats optimiserIR(IRModule& mod, int niveau = 2);

} // namespace hexal
