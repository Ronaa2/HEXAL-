#pragma once

#include "ir/ir.hpp"
#include "runtime/hx_runtime.h"

#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace hexal {

struct VMCoverageReport {
    std::unordered_map<std::string, std::set<int>> lignesExecutables;
    std::unordered_map<std::string, std::set<int>> lignesExecutees;
};

struct VMTestCaseResult {
    std::string nom;
    std::string fichier;
    int ligne = 1;
    bool reussi = true;
    std::string erreur;
};

struct VMMemoryStats {
    int64_t allocations = 0;
    int64_t liberations = 0;
    int64_t objetsActifs = 0;
    int64_t picObjets = 0;
};

struct VMFrameView {
    int funcIdx = 0;
    std::string nom;
    std::string fichier;
    int ligne = 1;
    const IRFunc* fn = nullptr;
    const std::vector<HxVal>* regs = nullptr;
};

struct VMDebugHook {
    std::function<void(HxRuntimeAPI* rt, const std::vector<VMFrameView>& stack,
                       const std::string& fichier, int ligne)> onLine;
    std::function<void(HxRuntimeAPI* rt, const std::vector<VMFrameView>& stack,
                       const std::string& message)> onException;
    std::function<bool()> shouldStop;
};

class IRVirtualMachine {
public:
    explicit IRVirtualMachine(const IRModule& mod, VMDebugHook* debugHook = nullptr);

    // Executes the IR module with given CLI arguments; returns process exit code (0 = ok, 1 = unhandled exception).
    int executer(const std::vector<std::string>& cliArgs = {},
                 VMCoverageReport* coverageOut = nullptr,
                 VMMemoryStats* memStatsOut = nullptr);

    // Executes module initialization followed by all native `tester "..."` blocks (HEXAL 3.1.0).
    int executerTestsNatifs(const std::vector<std::string>& cliArgs,
                            std::vector<VMTestCaseResult>& outResults,
                            VMCoverageReport* coverageOut = nullptr);

private:
    const IRModule& mod_;
    VMDebugHook* debugHook_ = nullptr;
    VMCoverageReport* coverage_ = nullptr;
    std::vector<VMFrameView> debugStack_;

    void execFunc(HxRuntimeAPI* rt, int funcIdx, const HxVal* args, int64_t argc, HxClosure* env, HxVal* retOut);
};

} // namespace hexal
