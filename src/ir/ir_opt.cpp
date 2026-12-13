#include "ir/ir_opt.hpp"

#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace hexal {

namespace {

enum class CK { None, Int, Float, Bool, Nul };

struct ConstVal {
    CK kind = CK::None;
    int64_t i = 0;
    double f = 0.0;
    bool b = false;
};

bool isPureOp(IROp op) {
    switch (op) {
        case IROp::CONST_NUL:
        case IROp::CONST_BOOL:
        case IROp::CONST_INT:
        case IROp::CONST_FLOAT:
        case IROp::CONST_STR:
        case IROp::MOV:
        case IROp::NOT:
        case IROp::EQ:
        case IROp::NEQ:
        case IROp::MAKE_LIST:
        case IROp::MAKE_DICT:
        case IROp::MAKE_TUPLE:
        case IROp::MAKE_SET:
            return true;
        default:
            return false;
    }
}

bool isAllocOp(IROp op) {
    return op == IROp::MAKE_LIST || op == IROp::MAKE_DICT ||
           op == IROp::MAKE_TUPLE || op == IROp::MAKE_SET;
}

bool isCseEligible(IROp op) {
    switch (op) {
        case IROp::ADD:
        case IROp::SUB:
        case IROp::MUL:
        case IROp::EQ:
        case IROp::NEQ:
        case IROp::LT:
        case IROp::LE:
        case IROp::GT:
        case IROp::GE:
        case IROp::NEG:
        case IROp::NOT:
            return true;
        default:
            return false;
    }
}

void optimizeFunction(IRFunc& fn, OptStats& stats, int niveau) {
    // Pass 1: Constant folding & algebraic simplification within basic blocks
    std::unordered_map<int, ConstVal> known;
    for (auto& ins : fn.code) {
        if (ins.op == IROp::LABEL || ins.op == IROp::TRY_ENTER || ins.op == IROp::TRY_LEAVE) {
            known.clear();
            continue;
        }

        // Track constants produced
        if (ins.op == IROp::CONST_INT) {
            known[ins.dst] = {CK::Int, ins.immI, 0.0, false};
            continue;
        }
        if (ins.op == IROp::CONST_FLOAT) {
            known[ins.dst] = {CK::Float, 0, ins.immF, false};
            continue;
        }
        if (ins.op == IROp::CONST_BOOL) {
            known[ins.dst] = {CK::Bool, 0, 0.0, ins.immI != 0};
            continue;
        }
        if (ins.op == IROp::CONST_NUL) {
            known[ins.dst] = {CK::Nul, 0, 0.0, false};
            continue;
        }
        if (ins.op == IROp::MOV) {
            auto it = known.find(ins.a);
            if (it != known.end()) known[ins.dst] = it->second;
            else known.erase(ins.dst);
            continue;
        }

        // Unary constant folding
        if (ins.op == IROp::NEG && known.count(ins.a)) {
            auto c = known[ins.a];
            if (c.kind == CK::Int) {
                ins.op = IROp::CONST_INT; ins.a = -1; ins.immI = -c.i;
                known[ins.dst] = {CK::Int, -c.i, 0.0, false};
                ++stats.foldedConstants;
                continue;
            }
            if (c.kind == CK::Float) {
                ins.op = IROp::CONST_FLOAT; ins.a = -1; ins.immF = -c.f;
                known[ins.dst] = {CK::Float, 0, -c.f, false};
                ++stats.foldedConstants;
                continue;
            }
        }
        if (ins.op == IROp::NOT && known.count(ins.a)) {
            auto c = known[ins.a];
            if (c.kind == CK::Bool) {
                ins.op = IROp::CONST_BOOL; ins.a = -1; ins.immI = c.b ? 0 : 1;
                known[ins.dst] = {CK::Bool, 0, 0.0, !c.b};
                ++stats.foldedConstants;
                continue;
            }
        }

        // Binary constant folding (integers & floats)
        auto ia = known.find(ins.a);
        auto ib = known.find(ins.b);
        if (ia != known.end() && ib != known.end()) {
            const ConstVal& ca = ia->second;
            const ConstVal& cb = ib->second;
            if (ca.kind == CK::Int && cb.kind == CK::Int) {
                bool folded = true;
                int64_t r = 0;
                bool isBoolRes = false;
                bool br = false;
                switch (ins.op) {
                    case IROp::ADD: r = ca.i + cb.i; break;
                    case IROp::SUB: r = ca.i - cb.i; break;
                    case IROp::MUL: r = ca.i * cb.i; break;
                    case IROp::FLOORDIV: if (cb.i != 0) { r = ca.i / cb.i; int64_t m = ca.i % cb.i; if (m != 0 && ((m < 0) != (cb.i < 0))) --r; } else folded = false; break;
                    case IROp::MOD: if (cb.i != 0) { r = ca.i % cb.i; if (r != 0 && ((r < 0) != (cb.i < 0))) r += cb.i; } else folded = false; break;
                    case IROp::EQ: isBoolRes = true; br = (ca.i == cb.i); break;
                    case IROp::NEQ: isBoolRes = true; br = (ca.i != cb.i); break;
                    case IROp::LT: isBoolRes = true; br = (ca.i < cb.i); break;
                    case IROp::LE: isBoolRes = true; br = (ca.i <= cb.i); break;
                    case IROp::GT: isBoolRes = true; br = (ca.i > cb.i); break;
                    case IROp::GE: isBoolRes = true; br = (ca.i >= cb.i); break;
                    default: folded = false; break;
                }
                if (folded) {
                    ins.a = -1; ins.b = -1;
                    if (isBoolRes) {
                        ins.op = IROp::CONST_BOOL; ins.immI = br ? 1 : 0;
                        known[ins.dst] = {CK::Bool, 0, 0.0, br};
                    } else {
                        ins.op = IROp::CONST_INT; ins.immI = r;
                        known[ins.dst] = {CK::Int, r, 0.0, false};
                    }
                    ++stats.foldedConstants;
                    continue;
                }
            } else if ((ca.kind == CK::Float || ca.kind == CK::Int) &&
                       (cb.kind == CK::Float || cb.kind == CK::Int)) {
                double da = ca.kind == CK::Float ? ca.f : static_cast<double>(ca.i);
                double db = cb.kind == CK::Float ? cb.f : static_cast<double>(cb.i);
                bool folded = true;
                double r = 0;
                switch (ins.op) {
                    case IROp::ADD: r = da + db; break;
                    case IROp::SUB: r = da - db; break;
                    case IROp::MUL: r = da * db; break;
                    case IROp::DIV: if (db != 0.0) r = da / db; else folded = false; break;
                    default: folded = false; break;
                }
                if (folded) {
                    ins.op = IROp::CONST_FLOAT; ins.a = -1; ins.b = -1; ins.immF = r;
                    known[ins.dst] = {CK::Float, 0, r, false};
                    ++stats.foldedConstants;
                    continue;
                }
            }
        }

        // Algebraic identities (x + 0, 0 + x, x - 0, x * 1, 1 * x, x * 0, 0 * x)
        if (ins.op == IROp::ADD) {
            if (ib != known.end() && ib->second.kind == CK::Int && ib->second.i == 0 &&
                ia != known.end() && ia->second.kind == CK::Int) {
                ins.op = IROp::MOV; ins.b = -1;
                ++stats.simplifiedOps;
            } else if (ia != known.end() && ia->second.kind == CK::Int && ia->second.i == 0 &&
                       ib != known.end() && ib->second.kind == CK::Int) {
                ins.op = IROp::MOV; ins.a = ins.b; ins.b = -1;
                ++stats.simplifiedOps;
            }
        } else if (ins.op == IROp::SUB) {
            if (ib != known.end() && ib->second.kind == CK::Int && ib->second.i == 0 &&
                ia != known.end() && ia->second.kind == CK::Int) {
                ins.op = IROp::MOV; ins.b = -1;
                ++stats.simplifiedOps;
            }
        } else if (ins.op == IROp::MUL) {
            if (ib != known.end() && ib->second.kind == CK::Int && ib->second.i == 1 &&
                ia != known.end() && ia->second.kind == CK::Int) {
                ins.op = IROp::MOV; ins.b = -1;
                ++stats.simplifiedOps;
            } else if (ia != known.end() && ia->second.kind == CK::Int && ia->second.i == 1 &&
                       ib != known.end() && ib->second.kind == CK::Int) {
                ins.op = IROp::MOV; ins.a = ins.b; ins.b = -1;
                ++stats.simplifiedOps;
            } else if ((ib != known.end() && ib->second.kind == CK::Int && ib->second.i == 0 &&
                        ia != known.end() && ia->second.kind == CK::Int) ||
                       (ia != known.end() && ia->second.kind == CK::Int && ia->second.i == 0 &&
                        ib != known.end() && ib->second.kind == CK::Int)) {
                ins.op = IROp::CONST_INT; ins.a = -1; ins.b = -1; ins.immI = 0;
                known[ins.dst] = {CK::Int, 0, 0.0, false};
                ++stats.simplifiedOps;
                continue;
            }
        }

        // Constant branch simplification
        if ((ins.op == IROp::JMP_IF_FALSE || ins.op == IROp::JMP_IF_TRUE) && known.count(ins.a)) {
            auto c = known[ins.a];
            if (c.kind == CK::Bool) {
                bool take = (ins.op == IROp::JMP_IF_TRUE) ? c.b : !c.b;
                if (take) {
                    ins.op = IROp::JMP; ins.a = -1;
                } else {
                    ins.op = IROp::SET_LINE; ins.a = -1; ins.immI = -1; // no-op sentinel removed below
                }
                ++stats.simplifiedOps;
                continue;
            }
        }

        // Any other write invalidates dst in known map
        if (ins.dst >= 0) known.erase(ins.dst);
        if (ins.op == IROp::ITER_BEGIN && ins.a >= 0) known.erase(ins.a);
        if (ins.op == IROp::CATCH_CHECK && ins.a >= 0) known.erase(ins.a);
    }

    // Pass 1.5: Peephole NOT + JMP_IF_FALSE/TRUE fusion and basic-block copy propagation
    {
        std::unordered_map<int, int> regUseCount;
        for (const auto& ins : fn.code) {
            if (ins.a >= 0 && ins.op != IROp::ITER_BEGIN && ins.op != IROp::CATCH_CHECK) ++regUseCount[ins.a];
            if (ins.b >= 0) ++regUseCount[ins.b];
            if (ins.c >= 0) ++regUseCount[ins.c];
            for (int r : ins.regs) if (r >= 0) ++regUseCount[r];
        }
        for (size_t i = 0; i + 1 < fn.code.size(); ++i) {
            auto& cur = fn.code[i];
            auto& nxt = fn.code[i + 1];
            if (cur.op == IROp::NOT && (nxt.op == IROp::JMP_IF_FALSE || nxt.op == IROp::JMP_IF_TRUE) &&
                nxt.a == cur.dst && regUseCount[cur.dst] == 1) {
                nxt.op = (nxt.op == IROp::JMP_IF_FALSE) ? IROp::JMP_IF_TRUE : IROp::JMP_IF_FALSE;
                nxt.a = cur.a;
                cur.op = IROp::SET_LINE; cur.dst = -1; cur.a = -1; cur.immI = -1;
                ++stats.simplifiedOps;
            }
        }

        // Local copy propagation within basic blocks (skipping named debug registers so DAP stays exact)
        std::unordered_map<int, int> copyOf;
        auto resolveCopy = [&](int r) {
            int cur = r;
            int guard = 0;
            while (guard++ < 8) {
                auto it = copyOf.find(cur);
                if (it == copyOf.end()) break;
                cur = it->second;
            }
            return cur;
        };
        auto invalidateReg = [&](int r) {
            if (r < 0) return;
            copyOf.erase(r);
            for (auto it = copyOf.begin(); it != copyOf.end(); ) {
                if (it->second == r) it = copyOf.erase(it);
                else ++it;
            }
        };
        for (auto& ins : fn.code) {
            if (ins.op == IROp::LABEL || ins.op == IROp::TRY_ENTER || ins.op == IROp::TRY_LEAVE ||
                ins.op == IROp::JMP || ins.op == IROp::JMP_IF_FALSE || ins.op == IROp::JMP_IF_TRUE) {
                if (ins.a >= 0 && (ins.op == IROp::JMP_IF_FALSE || ins.op == IROp::JMP_IF_TRUE)) {
                    int nr = resolveCopy(ins.a);
                    if (nr != ins.a) { ins.a = nr; ++stats.propagatedCopies; }
                }
                copyOf.clear();
                continue;
            }
            if (ins.a >= 0 && ins.op != IROp::ITER_BEGIN && ins.op != IROp::CATCH_CHECK) {
                int nr = resolveCopy(ins.a);
                if (nr != ins.a) { ins.a = nr; ++stats.propagatedCopies; }
            }
            if (ins.b >= 0) {
                int nr = resolveCopy(ins.b);
                if (nr != ins.b) { ins.b = nr; ++stats.propagatedCopies; }
            }
            if (ins.c >= 0) {
                int nr = resolveCopy(ins.c);
                if (nr != ins.c) { ins.c = nr; ++stats.propagatedCopies; }
            }
            for (int& r : ins.regs) {
                if (r >= 0) {
                    int nr = resolveCopy(r);
                    if (nr != r) { r = nr; ++stats.propagatedCopies; }
                }
            }
            if (ins.op == IROp::MOV && ins.dst >= 0 && ins.a >= 0 && ins.dst != ins.a && !fn.regNames.count(ins.dst)) {
                invalidateReg(ins.dst);
                copyOf[ins.dst] = ins.a;
            } else {
                invalidateReg(ins.dst);
                if (ins.op == IROp::ITER_BEGIN || ins.op == IROp::CATCH_CHECK) invalidateReg(ins.a);
            }
        }
        // Local Common Subexpression Elimination (CSE) within basic blocks
        struct ExprKey {
            int op = 0;
            int a = -1;
            int b = -1;
            bool operator==(const ExprKey& o) const { return op == o.op && a == o.a && b == o.b; }
        };
        struct ExprKeyHash {
            size_t operator()(const ExprKey& k) const {
                return (static_cast<size_t>(k.op) * 1315423911u) ^
                       (static_cast<size_t>(k.a + 17) * 2654435761u) ^
                       static_cast<size_t>(k.b + 31);
            }
        };
        std::unordered_map<ExprKey, int, ExprKeyHash> availExprs;
        auto invalidateExprsUsing = [&](int r) {
            if (r < 0) return;
            for (auto it = availExprs.begin(); it != availExprs.end(); ) {
                if (it->first.a == r || it->first.b == r || it->second == r) it = availExprs.erase(it);
                else ++it;
            }
        };
        for (auto& ins : fn.code) {
            if (ins.op == IROp::LABEL || ins.op == IROp::TRY_ENTER || ins.op == IROp::TRY_LEAVE ||
                ins.op == IROp::JMP || ins.op == IROp::JMP_IF_FALSE || ins.op == IROp::JMP_IF_TRUE) {
                availExprs.clear();
                continue;
            }
            if (isCseEligible(ins.op) && ins.dst >= 0 && ins.a >= 0) {
                int ea = ins.a, eb = ins.b;
                // Canonicalize commutative operations
                if ((ins.op == IROp::MUL || ins.op == IROp::EQ || ins.op == IROp::NEQ) && eb >= 0 && eb < ea) {
                    std::swap(ea, eb);
                }
                ExprKey k{static_cast<int>(ins.op), ea, eb};
                auto it = availExprs.find(k);
                if (it != availExprs.end() && it->second != ins.dst) {
                    ins.op = IROp::MOV;
                    ins.a = it->second;
                    ins.b = -1;
                    ++stats.eliminatedCSE;
                    invalidateExprsUsing(ins.dst);
                    continue;
                }
                invalidateExprsUsing(ins.dst);
                if (ins.dst != ins.a && ins.dst != ins.b) {
                    availExprs[k] = ins.dst;
                }
            } else {
                invalidateExprsUsing(ins.dst);
                if (ins.op == IROp::ITER_BEGIN || ins.op == IROp::CATCH_CHECK) invalidateExprsUsing(ins.a);
            }
        }
    }

    // Pass 2: Remove no-ops, redundant jumps to immediately following label, and unreachable code
    std::vector<IRInst> cleaned;
    cleaned.reserve(fn.code.size());
    bool unreachable = false;
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        if (ins.op == IROp::SET_LINE && ins.immI < 0) continue;
        if (ins.op == IROp::LABEL || ins.op == IROp::TRY_ENTER || ins.op == IROp::TRY_LEAVE) {
            unreachable = false;
            cleaned.push_back(ins);
            continue;
        }
        if (unreachable) {
            ++stats.removedUnreachable;
            continue;
        }
        if (ins.op == IROp::JMP && i + 1 < fn.code.size() &&
            fn.code[i + 1].op == IROp::LABEL && fn.code[i + 1].labelId == ins.labelId) {
            ++stats.removedRedundantJmps;
            continue;
        }
        cleaned.push_back(ins);
        if (ins.op == IROp::JMP || ins.op == IROp::RET || ins.op == IROp::THROW) {
            unreachable = true;
        }
    }
    fn.code = std::move(cleaned);

    // Pass 3: Fixpoint Dead Code Elimination + Escape/Unused Pure Allocation Elimination
    for (int dcePass = 0; dcePass < 4; ++dcePass) {
        std::unordered_set<int> usedRegs;
        for (const auto& ins : fn.code) {
            if (ins.a >= 0 && ins.op != IROp::ITER_BEGIN && ins.op != IROp::CATCH_CHECK) usedRegs.insert(ins.a);
            if (ins.b >= 0) usedRegs.insert(ins.b);
            if (ins.c >= 0) usedRegs.insert(ins.c);
            for (int r : ins.regs) if (r >= 0) usedRegs.insert(r);
        }
        std::vector<IRInst> afterDce;
        afterDce.reserve(fn.code.size());
        int removedThisPass = 0;
        for (const auto& ins : fn.code) {
            bool canEliminate = isPureOp(ins.op) && ins.dst >= 0 && !usedRegs.count(ins.dst) &&
                                (niveau >= 2 || !fn.regNames.count(ins.dst));
            if (canEliminate) {
                ++stats.removedDeadInsts;
                if (isAllocOp(ins.op)) ++stats.eliminatedAllocs;
                ++removedThisPass;
                continue;
            }
            afterDce.push_back(ins);
        }
        fn.code = std::move(afterDce);
        if (removedThisPass == 0) break;
    }
}

bool isInlineableLeaf(const IRFunc& callee) {
    if (callee.code.empty() || callee.code.size() > 24) return false;
    for (const auto& ins : callee.code) {
        switch (ins.op) {
            case IROp::TRY_ENTER:
            case IROp::TRY_LEAVE:
            case IROp::THROW:
            case IROp::CATCH_CHECK:
            case IROp::GET_EXC:
            case IROp::CLEAR_EXC:
            case IROp::RESTORE_EXC:
            case IROp::MAKE_CLOSURE:
            case IROp::LOAD_CAPTURE:
            case IROp::STORE_CAPTURE:
            case IROp::ARG_COUNT:
            case IROp::CALL_DIRECT:
            case IROp::CALL_VAL:
            case IROp::CALL_BUILTIN:
            case IROp::CALL_METHOD:
            case IROp::CALL_SUPER:
                return false;
            default:
                break;
        }
    }
    return true;
}

void inlineSmallLeafCalls(IRModule& mod, OptStats& stats) {
    for (size_t fi = 0; fi < mod.functions.size(); ++fi) {
        auto& caller = mod.functions[fi];
        // Do not bloat huge functions
        if (caller.code.size() > 4000) continue;
        std::vector<IRInst> out;
        out.reserve(caller.code.size());
        bool changed = false;
        for (const auto& ins : caller.code) {
            if (ins.op == IROp::CALL_DIRECT && ins.funcIdx >= 0 &&
                static_cast<size_t>(ins.funcIdx) != fi &&
                static_cast<size_t>(ins.funcIdx) < mod.functions.size()) {
                const auto& callee = mod.functions[static_cast<size_t>(ins.funcIdx)];
                if (isInlineableLeaf(callee) && caller.numRegs + callee.numRegs < 2048) {
                    int regBase = caller.numRegs;
                    caller.numRegs += callee.numRegs;
                    int lblBase = caller.numLabels;
                    caller.numLabels += callee.numLabels;
                    int endLbl = caller.newLabel();
                    auto mapR = [&](int r) { return r >= 0 ? (regBase + r) : -1; };

                    for (const auto& ci : callee.code) {
                        if (ci.op == IROp::SET_LINE) continue;
                        if (ci.op == IROp::LOAD_ARG) {
                            IRInst ni;
                            if (ci.immI >= 0 && static_cast<size_t>(ci.immI) < ins.regs.size()) {
                                ni.op = IROp::MOV;
                                ni.dst = mapR(ci.dst);
                                ni.a = ins.regs[static_cast<size_t>(ci.immI)];
                            } else {
                                ni.op = IROp::CONST_NUL;
                                ni.dst = mapR(ci.dst);
                            }
                            out.push_back(std::move(ni));
                            continue;
                        }
                        if (ci.op == IROp::RET) {
                            if (ins.dst >= 0 && ci.a >= 0) {
                                IRInst mv;
                                mv.op = IROp::MOV;
                                mv.dst = ins.dst;
                                mv.a = mapR(ci.a);
                                out.push_back(std::move(mv));
                            }
                            IRInst jp;
                            jp.op = IROp::JMP;
                            jp.labelId = endLbl;
                            out.push_back(std::move(jp));
                            continue;
                        }
                        IRInst ni = ci;
                        ni.dst = mapR(ci.dst);
                        ni.a = mapR(ci.a);
                        ni.b = mapR(ci.b);
                        ni.c = mapR(ci.c);
                        for (int& r : ni.regs) r = mapR(r);
                        if (ci.labelId >= 0) ni.labelId = lblBase + ci.labelId;
                        out.push_back(std::move(ni));
                    }
                    IRInst el; el.op = IROp::LABEL; el.labelId = endLbl;
                    out.push_back(std::move(el));
                    ++stats.inlinedCalls;
                    changed = true;
                    continue;
                }
            }
            out.push_back(ins);
        }
        if (changed) caller.code = std::move(out);
    }
}

} // namespace

OptStats optimiserIR(IRModule& mod, int niveau) {
    OptStats stats;
    if (niveau <= 0) return stats;
    for (auto& fn : mod.functions) {
        optimizeFunction(fn, stats, niveau);
    }
    if (niveau >= 2) {
        inlineSmallLeafCalls(mod, stats);
        if (stats.inlinedCalls > 0) {
            for (auto& fn : mod.functions) {
                optimizeFunction(fn, stats, niveau);
            }
        }
    }
    return stats;
}

} // namespace hexal
