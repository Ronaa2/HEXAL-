#include "ir/ir_vm.hpp"
#include "runtime/hx_internal.hpp"

#include <unordered_map>

namespace hexal {

IRVirtualMachine::IRVirtualMachine(const IRModule& mod, VMDebugHook* debugHook)
    : mod_(mod), debugHook_(debugHook) {}

static void collectExecutableLines(const IRModule& mod, VMCoverageReport& cov) {
    for (const auto& fn : mod.functions) {
        if (fn.fichier.empty()) continue;
        for (const auto& ins : fn.code) {
            if (ins.op == IROp::SET_LINE && ins.immI > 0) {
                cov.lignesExecutables[fn.fichier].insert(static_cast<int>(ins.immI));
            }
        }
    }
}

int IRVirtualMachine::executer(const std::vector<std::string>& cliArgs,
                               VMCoverageReport* coverageOut,
                               VMMemoryStats* memStatsOut) {
    coverage_ = coverageOut;
    if (coverage_) collectExecutableLines(mod_, *coverage_);

    std::vector<char*> argv;
    std::vector<std::string> owned = cliArgs;
    for (auto& s : owned) argv.push_back(s.data());

    if (memStatsOut) hx_mem_reset_stats();

    HxRuntimeAPI rt{};
    hx_runtime_init(&rt, static_cast<int>(argv.size()), argv.empty() ? nullptr : argv.data(),
                    static_cast<uint64_t>(std::max(mod_.globalCount, 16)));

    HxVal ret = hx_nul();
    execFunc(&rt, mod_.entryFuncIdx, nullptr, 0, nullptr, &ret);

    int exitCode = 0;
    if (rt.has_exception) {
        rt.print_unhandled_exc(&rt);
        exitCode = 1;
    }
    rt.release(&ret);
    hx_runtime_shutdown(&rt);
    if (memStatsOut) {
        hx_mem_get_stats(&memStatsOut->allocations, &memStatsOut->liberations,
                         &memStatsOut->objetsActifs, &memStatsOut->picObjets);
    }
    coverage_ = nullptr;
    return exitCode;
}

int IRVirtualMachine::executerTestsNatifs(const std::vector<std::string>& cliArgs,
                                          std::vector<VMTestCaseResult>& outResults,
                                          VMCoverageReport* coverageOut) {
    outResults.clear();
    coverage_ = coverageOut;
    if (coverage_) collectExecutableLines(mod_, *coverage_);

    std::vector<char*> argv;
    std::vector<std::string> owned = cliArgs;
    for (auto& s : owned) argv.push_back(s.data());

    HxRuntimeAPI rt{};
    hx_runtime_init(&rt, static_cast<int>(argv.size()), argv.empty() ? nullptr : argv.data(),
                    static_cast<uint64_t>(std::max(mod_.globalCount, 16)));

    HxVal ret = hx_nul();
    execFunc(&rt, mod_.entryFuncIdx, nullptr, 0, nullptr, &ret);
    rt.release(&ret);

    if (rt.has_exception) {
        HxVal ev = hx_nul();
        rt.get_exc(&rt, &ev);
        outResults.push_back({"<initialisation>", mod_.functions[0].fichier, 1, false, hx_val_to_string(ev)});
        rt.release(&ev);
        hx_runtime_shutdown(&rt);
        coverage_ = nullptr;
        return 1;
    }

    int failures = 0;
    for (const auto& tc : mod_.tests) {
        VMTestCaseResult tr;
        tr.nom = tc.nom;
        tr.fichier = tc.fichier;
        tr.ligne = tc.ligne;
        rt.clear_exc(&rt);
        HxVal tres = hx_nul();
        execFunc(&rt, tc.funcIdx, nullptr, 0, nullptr, &tres);
        rt.release(&tres);
        if (rt.has_exception) {
            HxVal ev = hx_nul();
            rt.get_exc(&rt, &ev);
            tr.reussi = false;
            tr.erreur = hx_val_to_string(ev);
            rt.release(&ev);
            rt.clear_exc(&rt);
            ++failures;
        } else {
            tr.reussi = true;
        }
        outResults.push_back(std::move(tr));
    }

    hx_runtime_shutdown(&rt);
    coverage_ = nullptr;
    return failures == 0 ? 0 : 1;
}

void IRVirtualMachine::execFunc(HxRuntimeAPI* rt, int funcIdx, const HxVal* args, int64_t argc, HxClosure* env, HxVal* retOut) {
    const IRFunc& fn = mod_.functions[static_cast<size_t>(funcIdx)];

    // Map labels to instruction indices
    std::vector<size_t> labelPos(static_cast<size_t>(fn.numLabels), fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        if (fn.code[i].op == IROp::LABEL && fn.code[i].labelId >= 0) {
            labelPos[static_cast<size_t>(fn.code[i].labelId)] = i;
        }
    }

    // Precompute active catch handler label for every PC
    std::vector<int> handlerAtPc(fn.code.size(), -1);
    {
        std::vector<int> tryStack;
        for (size_t i = 0; i < fn.code.size(); ++i) {
            if (fn.code[i].op == IROp::TRY_ENTER) tryStack.push_back(fn.code[i].labelId);
            else if (fn.code[i].op == IROp::TRY_LEAVE && !tryStack.empty()) tryStack.pop_back();
            handlerAtPc[i] = tryStack.empty() ? -1 : tryStack.back();
        }
    }

    rt->frame_push(rt, fn.nomAffiche.c_str(), fn.fichier.c_str(), fn.ligneDebut);
    if (rt->has_exception) return;

    std::vector<HxVal> regs(static_cast<size_t>(std::max(fn.numRegs, 1)), hx_nul());

    bool pushedDebug = false;
    if (debugHook_) {
        VMFrameView fv;
        fv.funcIdx = funcIdx;
        fv.nom = fn.nomAffiche;
        fv.fichier = fn.fichier;
        fv.ligne = fn.ligneDebut;
        fv.fn = &fn;
        fv.regs = &regs;
        debugStack_.push_back(std::move(fv));
        pushedDebug = true;
    }

    auto cleanup = [&]() {
        if (pushedDebug && !debugStack_.empty()) debugStack_.pop_back();
        for (auto& r : regs) rt->release(&r);
        rt->frame_pop(rt);
    };

    auto strAt = [&](int idx) -> const std::string& {
        static const std::string empty;
        if (idx < 0 || static_cast<size_t>(idx) >= mod_.strings.size()) return empty;
        return mod_.strings[static_cast<size_t>(idx)];
    };

    std::vector<HxVal> tmpArgs;
    for (size_t pc = 0; pc < fn.code.size(); ) {
        const IRInst& ins = fn.code[pc];
        bool jumped = false;

        switch (ins.op) {
            case IROp::LABEL:
            case IROp::TRY_ENTER:
            case IROp::TRY_LEAVE:
                break;

            case IROp::SET_LINE:
                rt->frame_line(rt, ins.immI);
                if (coverage_ && !fn.fichier.empty() && ins.immI > 0) {
                    coverage_->lignesExecutees[fn.fichier].insert(static_cast<int>(ins.immI));
                }
                if (debugHook_) {
                    if (!debugStack_.empty()) debugStack_.back().ligne = static_cast<int>(ins.immI);
                    if (debugHook_->onLine) {
                        debugHook_->onLine(rt, debugStack_, fn.fichier, static_cast<int>(ins.immI));
                    }
                    if (debugHook_->shouldStop && debugHook_->shouldStop()) {
                        cleanup();
                        return;
                    }
                }
                break;

            case IROp::CONST_NUL: {
                HxVal v = hx_nul();
                rt->copy_val(&regs[ins.dst], &v);
                break;
            }
            case IROp::CONST_BOOL: {
                HxVal v = hx_bool(ins.immI != 0);
                rt->copy_val(&regs[ins.dst], &v);
                break;
            }
            case IROp::CONST_INT: {
                HxVal v = hx_int(ins.immI);
                rt->copy_val(&regs[ins.dst], &v);
                break;
            }
            case IROp::CONST_FLOAT: {
                HxVal v = hx_float(ins.immF);
                rt->copy_val(&regs[ins.dst], &v);
                break;
            }
            case IROp::CONST_STR: {
                const auto& s = strAt(ins.strIdx);
                rt->make_str(rt, s.data(), static_cast<int64_t>(s.size()), &regs[ins.dst]);
                break;
            }
            case IROp::MOV:
                rt->copy_val(&regs[ins.dst], &regs[ins.a]);
                break;

            case IROp::LOAD_ARG: {
                if (ins.immI >= 0 && ins.immI < argc && args) {
                    rt->copy_val(&regs[ins.dst], &args[ins.immI]);
                } else {
                    HxVal v = hx_nul();
                    rt->copy_val(&regs[ins.dst], &v);
                }
                break;
            }
            case IROp::ARG_COUNT: {
                HxVal v = hx_int(argc);
                rt->copy_val(&regs[ins.dst], &v);
                break;
            }
            case IROp::LOAD_GLOBAL:
                rt->global_get(rt, ins.immI, &regs[ins.dst]);
                break;
            case IROp::STORE_GLOBAL:
                rt->global_set(rt, ins.immI, &regs[ins.a]);
                break;
            case IROp::LOAD_CAPTURE:
                rt->capture_get(rt, env, ins.immI, &regs[ins.dst]);
                break;
            case IROp::STORE_CAPTURE:
                rt->capture_set(rt, env, ins.immI, &regs[ins.a]);
                break;
            case IROp::MAKE_CELL:
                rt->make_cell(rt, &regs[ins.a], &regs[ins.dst]);
                break;
            case IROp::CELL_GET:
                rt->cell_get(rt, &regs[ins.a], &regs[ins.dst]);
                break;
            case IROp::CELL_SET:
                rt->cell_set(rt, &regs[ins.a], &regs[ins.b]);
                break;

            case IROp::ADD: rt->op_add(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::SUB: rt->op_sub(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::MUL: rt->op_mul(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::DIV: rt->op_div(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::FLOORDIV: rt->op_floordiv(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::MOD: rt->op_mod(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::POW: rt->op_pow(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::NEG: rt->op_neg(rt, &regs[ins.a], &regs[ins.dst]); break;
            case IROp::NOT: rt->op_not(rt, &regs[ins.a], &regs[ins.dst]); break;
            case IROp::EQ: rt->op_eq(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::NEQ: rt->op_neq(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::LT: rt->op_lt(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::LE: rt->op_le(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::GT: rt->op_gt(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::GE: rt->op_ge(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;
            case IROp::OP_IN: rt->op_in(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]); break;

            case IROp::MAKE_LIST:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->make_list(rt, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            case IROp::MAKE_DICT:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->make_dict(rt, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size() / 2), &regs[ins.dst]);
                break;
            case IROp::MAKE_KWARGS:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->make_kwargs(rt, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size() / 2), &regs[ins.dst]);
                break;
            case IROp::MAKE_TUPLE:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->make_tuple(rt, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            case IROp::MAKE_SET:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->make_set(rt, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            case IROp::FORMAT_STR:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->format_str(rt, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            case IROp::INDEX_GET:
                rt->index_get(rt, &regs[ins.a], &regs[ins.b], &regs[ins.dst]);
                break;
            case IROp::INDEX_SET:
                rt->index_set(rt, &regs[ins.a], &regs[ins.b], &regs[ins.c]);
                break;
            case IROp::SLICE_GET:
                rt->slice_get(rt, &regs[ins.regs[0]], &regs[ins.regs[1]], &regs[ins.regs[2]], &regs[ins.regs[3]], &regs[ins.dst]);
                break;
            case IROp::ITER_BEGIN: {
                int64_t cnt = rt->iter_begin(rt, &regs[ins.b], &regs[ins.a]);
                HxVal cv = hx_int(cnt);
                rt->copy_val(&regs[ins.dst], &cv);
                break;
            }
            case IROp::ITER_ITEM: {
                int64_t idx = rt->to_i64(rt, &regs[ins.b]);
                rt->iter_item(rt, &regs[ins.a], idx, &regs[ins.dst]);
                break;
            }

            case IROp::MAKE_CLOSURE: {
                auto* cl = new HxClosure();
                cl->name = strAt(ins.strIdx);
                cl->arity = ins.immI;
                for (int r : ins.regs) {
                    HxVal c = regs[r];
                    hx_retain_val(c);
                    cl->captures.push_back(c);
                }
                int targetFi = ins.funcIdx;
                cl->native_fn = [this, targetFi, cl](HxRuntimeAPI* crt, const HxVal* cargs, int64_t cargc, HxVal* cout) {
                    execFunc(crt, targetFi, cargs, cargc, cl, cout);
                };
                hx_assign_out(&regs[ins.dst], hx_make_obj_val(cl));
                break;
            }
            case IROp::CALL_DIRECT: {
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                execFunc(rt, ins.funcIdx, tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), nullptr, &regs[ins.dst]);
                break;
            }
            case IROp::CALL_VAL: {
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->call_val(rt, &regs[ins.a], tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            }
            case IROp::CALL_BUILTIN: {
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->builtin_call(rt, strAt(ins.strIdx).c_str(), tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            }
            case IROp::CALL_METHOD: {
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->method_call(rt, &regs[ins.a], strAt(ins.strIdx).c_str(), tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            }
            case IROp::CALL_SUPER: {
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->super_call(rt, &regs[ins.a], strAt(ins.strIdx).c_str(), strAt(ins.strIdx2).c_str(),
                               tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            }

            case IROp::ATTR_GET:
                rt->attr_get(rt, &regs[ins.a], strAt(ins.strIdx).c_str(), &regs[ins.dst]);
                break;
            case IROp::ATTR_SET:
                rt->attr_set(rt, &regs[ins.a], strAt(ins.strIdx).c_str(), &regs[ins.b]);
                break;
            case IROp::REG_CLASS:
                rt->register_class(rt, strAt(ins.strIdx).c_str(), strAt(ins.strIdx2).c_str(), ins.immI);
                break;
            case IROp::REG_METHOD:
                rt->register_method(rt, strAt(ins.strIdx).c_str(), strAt(ins.strIdx2).c_str(), &regs[ins.a]);
                break;
            case IROp::REG_FIELD:
                rt->register_field(rt, strAt(ins.strIdx).c_str(), strAt(ins.strIdx2).c_str(), &regs[ins.a]);
                break;
            case IROp::MAKE_ENUM:
                tmpArgs.clear(); for (int r : ins.regs) tmpArgs.push_back(regs[r]);
                rt->make_enum(rt, strAt(ins.strIdx).c_str(), strAt(ins.strIdx2).c_str(),
                              tmpArgs.data(), static_cast<int64_t>(tmpArgs.size()), &regs[ins.dst]);
                break;
            case IROp::LOAD_STDLIB:
                rt->get_stdlib(rt, strAt(ins.strIdx).c_str(), &regs[ins.dst]);
                break;

            case IROp::JMP:
                pc = labelPos[static_cast<size_t>(ins.labelId)];
                jumped = true;
                break;
            case IROp::JMP_IF_FALSE:
                if (!rt->to_bool(rt, &regs[ins.a])) {
                    pc = labelPos[static_cast<size_t>(ins.labelId)];
                    jumped = true;
                }
                break;
            case IROp::JMP_IF_TRUE:
                if (rt->to_bool(rt, &regs[ins.a])) {
                    pc = labelPos[static_cast<size_t>(ins.labelId)];
                    jumped = true;
                }
                break;
            case IROp::RET:
                if (retOut) rt->copy_val(retOut, &regs[ins.a]);
                cleanup();
                return;

            case IROp::THROW:
                rt->throw_val(rt, &regs[ins.a]);
                break;
            case IROp::CATCH_CHECK: {
                int64_t matched = rt->catch_check(rt, strAt(ins.strIdx).c_str(), &regs[ins.a]);
                HxVal mv = hx_bool(matched != 0);
                rt->copy_val(&regs[ins.dst], &mv);
                break;
            }
            case IROp::GET_EXC:
                rt->get_exc(rt, &regs[ins.dst]);
                break;
            case IROp::CLEAR_EXC:
                rt->clear_exc(rt);
                break;
            case IROp::RESTORE_EXC:
                rt->restore_exc(rt, &regs[ins.a]);
                break;
        }

        bool skipExcCheck = (ins.op == IROp::LABEL || ins.op == IROp::TRY_ENTER || ins.op == IROp::TRY_LEAVE ||
                             ins.op == IROp::SET_LINE || ins.op == IROp::JMP || ins.op == IROp::JMP_IF_FALSE ||
                             ins.op == IROp::JMP_IF_TRUE || ins.op == IROp::RESTORE_EXC || ins.op == IROp::GET_EXC ||
                             ins.op == IROp::CLEAR_EXC || ins.op == IROp::CATCH_CHECK);
        if (rt->has_exception && !skipExcCheck) {
            if (debugHook_ && debugHook_->onException) {
                HxVal ev = hx_nul();
                rt->get_exc(rt, &ev);
                debugHook_->onException(rt, debugStack_, hx_val_to_string(ev));
                rt->release(&ev);
            }
            int h = handlerAtPc[pc];
            if (h >= 0) {
                pc = labelPos[static_cast<size_t>(h)];
                continue;
            }
            cleanup();
            return;
        }
        if (!jumped) ++pc;
    }

    cleanup();
}

} // namespace hexal
