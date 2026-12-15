#include "ir/ir_builder.hpp"
#include "sema/modules.hpp"

#include <algorithm>
#include <functional>
#include <sstream>

namespace hexal {

static const char* irOpName(IROp op) {
    switch (op) {
        case IROp::CONST_NUL: return "CONST_NUL";
        case IROp::CONST_BOOL: return "CONST_BOOL";
        case IROp::CONST_INT: return "CONST_INT";
        case IROp::CONST_FLOAT: return "CONST_FLOAT";
        case IROp::CONST_STR: return "CONST_STR";
        case IROp::MOV: return "MOV";
        case IROp::LOAD_ARG: return "LOAD_ARG";
        case IROp::ARG_COUNT: return "ARG_COUNT";
        case IROp::LOAD_GLOBAL: return "LOAD_GLOBAL";
        case IROp::STORE_GLOBAL: return "STORE_GLOBAL";
        case IROp::LOAD_CAPTURE: return "LOAD_CAPTURE";
        case IROp::STORE_CAPTURE: return "STORE_CAPTURE";
        case IROp::MAKE_CELL: return "MAKE_CELL";
        case IROp::CELL_GET: return "CELL_GET";
        case IROp::CELL_SET: return "CELL_SET";
        case IROp::ADD: return "ADD";
        case IROp::SUB: return "SUB";
        case IROp::MUL: return "MUL";
        case IROp::DIV: return "DIV";
        case IROp::FLOORDIV: return "FLOORDIV";
        case IROp::MOD: return "MOD";
        case IROp::POW: return "POW";
        case IROp::NEG: return "NEG";
        case IROp::NOT: return "NOT";
        case IROp::EQ: return "EQ";
        case IROp::NEQ: return "NEQ";
        case IROp::LT: return "LT";
        case IROp::LE: return "LE";
        case IROp::GT: return "GT";
        case IROp::GE: return "GE";
        case IROp::OP_IN: return "IN";
        case IROp::MAKE_LIST: return "MAKE_LIST";
        case IROp::MAKE_DICT: return "MAKE_DICT";
        case IROp::MAKE_KWARGS: return "MAKE_KWARGS";
        case IROp::MAKE_TUPLE: return "MAKE_TUPLE";
        case IROp::MAKE_SET: return "MAKE_SET";
        case IROp::FORMAT_STR: return "FORMAT_STR";
        case IROp::INDEX_GET: return "INDEX_GET";
        case IROp::INDEX_SET: return "INDEX_SET";
        case IROp::SLICE_GET: return "SLICE_GET";
        case IROp::ITER_BEGIN: return "ITER_BEGIN";
        case IROp::ITER_ITEM: return "ITER_ITEM";
        case IROp::MAKE_CLOSURE: return "MAKE_CLOSURE";
        case IROp::CALL_DIRECT: return "CALL_DIRECT";
        case IROp::CALL_VAL: return "CALL_VAL";
        case IROp::CALL_BUILTIN: return "CALL_BUILTIN";
        case IROp::CALL_METHOD: return "CALL_METHOD";
        case IROp::CALL_SUPER: return "CALL_SUPER";
        case IROp::ATTR_GET: return "ATTR_GET";
        case IROp::ATTR_SET: return "ATTR_SET";
        case IROp::REG_CLASS: return "REG_CLASS";
        case IROp::REG_METHOD: return "REG_METHOD";
        case IROp::REG_FIELD: return "REG_FIELD";
        case IROp::MAKE_ENUM: return "MAKE_ENUM";
        case IROp::LOAD_STDLIB: return "LOAD_STDLIB";
        case IROp::LABEL: return "LABEL";
        case IROp::JMP: return "JMP";
        case IROp::JMP_IF_FALSE: return "JMP_IF_FALSE";
        case IROp::JMP_IF_TRUE: return "JMP_IF_TRUE";
        case IROp::RET: return "RET";
        case IROp::SET_LINE: return "SET_LINE";
        case IROp::TRY_ENTER: return "TRY_ENTER";
        case IROp::TRY_LEAVE: return "TRY_LEAVE";
        case IROp::THROW: return "THROW";
        case IROp::CATCH_CHECK: return "CATCH_CHECK";
        case IROp::GET_EXC: return "GET_EXC";
        case IROp::CLEAR_EXC: return "CLEAR_EXC";
        case IROp::RESTORE_EXC: return "RESTORE_EXC";
    }
    return "?";
}

std::string IRModule::dump() const {
    std::ostringstream o;
    o << "; === HEXAL IR Module (globals=" << globalCount << ", strings=" << strings.size() << ") ===\n";
    for (size_t fi = 0; fi < functions.size(); ++fi) {
        const auto& f = functions[fi];
        o << "\nfonction @" << f.nom << " (regs=" << f.numRegs << ") {\n";
        for (const auto& ins : f.code) {
            if (ins.op == IROp::LABEL) {
                o << "L" << ins.labelId << ":\n";
                continue;
            }
            o << "  " << irOpName(ins.op);
            if (ins.dst >= 0) o << " r" << ins.dst;
            if (ins.a >= 0) o << ", r" << ins.a;
            if (ins.b >= 0) o << ", r" << ins.b;
            if (ins.c >= 0) o << ", r" << ins.c;
            if (ins.op == IROp::CONST_INT || ins.op == IROp::CONST_BOOL || ins.op == IROp::LOAD_ARG ||
                ins.op == IROp::LOAD_GLOBAL || ins.op == IROp::STORE_GLOBAL || ins.op == IROp::LOAD_CAPTURE ||
                ins.op == IROp::STORE_CAPTURE || ins.op == IROp::SET_LINE) {
                o << " #" << ins.immI;
            } else if (ins.op == IROp::CONST_FLOAT) {
                o << " #" << ins.immF;
            }
            if (ins.strIdx >= 0 && static_cast<size_t>(ins.strIdx) < strings.size()) {
                o << " \"" << strings[static_cast<size_t>(ins.strIdx)] << "\"";
            }
            if (ins.funcIdx >= 0 && static_cast<size_t>(ins.funcIdx) < functions.size()) {
                o << " @" << functions[static_cast<size_t>(ins.funcIdx)].nom;
            }
            if (ins.labelId >= 0) o << " -> L" << ins.labelId;
            if (!ins.regs.empty()) {
                o << " [";
                for (size_t i = 0; i < ins.regs.size(); ++i) { if (i) o << ", "; o << "r" << ins.regs[i]; }
                o << "]";
            }
            o << "\n";
        }
        o << "}\n";
    }
    return o.str();
}

// ============================================================================
// IRBuilder Helpers
// ============================================================================

int IRBuilder::allocGlobal(const std::string& uniqueName) {
    auto it = globals_.find(uniqueName);
    if (it != globals_.end()) return it->second;
    int idx = mod_.globalCount++;
    globals_[uniqueName] = idx;
    mod_.globalNames[uniqueName] = idx;
    return idx;
}

void IRBuilder::pushScope() {
    curCtx().scopes.emplace_back();
}

void IRBuilder::popScope() {
    if (!curCtx().scopes.empty()) curCtx().scopes.pop_back();
}

IRBuilder::VarBinding* IRBuilder::lookupLocal(const std::string& name) {
    auto& scopes = curCtx().scopes;
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
        auto f = it->find(name);
        if (f != it->end()) return &f->second;
    }
    return nullptr;
}

IRBuilder::VarBinding* IRBuilder::resolveVar(const std::string& name) {
    if (auto* b = lookupLocal(name)) return b;
    // Check outer function scopes for closure capture
    if (ctxStack_.size() > 1) {
        // Check if already captured in current function
        auto cit = curCtx().captureMap.find(name);
        if (cit != curCtx().captureMap.end()) {
            VarBinding vb;
            vb.isCapture = true;
            vb.isCell = true;
            vb.slot = cit->second;
            curCtx().scopes.front()[name] = vb;
            return &curCtx().scopes.front()[name];
        }
        // Check enclosing non-top-level scopes
        for (int s = static_cast<int>(ctxStack_.size()) - 2; s >= 1; --s) {
            for (auto it = ctxStack_[s].scopes.rbegin(); it != ctxStack_[s].scopes.rend(); ++it) {
                if (it->count(name)) {
                    int capIdx = static_cast<int>(curCtx().captures.size());
                    curCtx().captures.push_back(name);
                    curCtx().captureMap[name] = capIdx;
                    VarBinding vb;
                    vb.isCapture = true;
                    vb.isCell = true;
                    vb.slot = capIdx;
                    curCtx().scopes.front()[name] = vb;
                    return &curCtx().scopes.front()[name];
                }
            }
        }
        // Check module-level globals in ctxStack_[0]
        for (auto it = ctxStack_[0].scopes.rbegin(); it != ctxStack_[0].scopes.rend(); ++it) {
            auto f = it->find(name);
            if (f != it->end() && f->second.isGlobal) return &f->second;
        }
    }
    return nullptr;
}

void IRBuilder::setLine(int line) {
    if (line > 0 && line != curCtx().lastLine) {
        curCtx().lastLine = line;
        IRInst ins;
        ins.op = IROp::SET_LINE;
        ins.immI = line;
        curFn().emit(ins);
    }
}

void IRBuilder::collectExprIdents(const ExprPtr& e, std::unordered_set<std::string>& idents) {
    if (!e) return;
    if (auto id = std::dynamic_pointer_cast<IdentExpr>(e)) { idents.insert(id->nom); return; }
    if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(e)) { for (const auto& p : ft->parties) collectExprIdents(p, idents); return; }
    if (auto l = std::dynamic_pointer_cast<ListeExpr>(e)) { for (const auto& x : l->elements) collectExprIdents(x, idents); return; }
    if (auto d = std::dynamic_pointer_cast<DicoExpr>(e)) { for (const auto& kv : d->paires) { collectExprIdents(kv.first, idents); collectExprIdents(kv.second, idents); } return; }
    if (auto t = std::dynamic_pointer_cast<TupleExpr>(e)) { for (const auto& x : t->elements) collectExprIdents(x, idents); return; }
    if (auto s = std::dynamic_pointer_cast<EnsembleExpr>(e)) { for (const auto& x : s->elements) collectExprIdents(x, idents); return; }
    if (auto u = std::dynamic_pointer_cast<UnaExpr>(e)) { collectExprIdents(u->operande, idents); return; }
    if (auto b = std::dynamic_pointer_cast<BinExpr>(e)) { collectExprIdents(b->gauche, idents); collectExprIdents(b->droite, idents); return; }
    if (auto a = std::dynamic_pointer_cast<AppelExpr>(e)) { collectExprIdents(a->cible, idents); for (const auto& x : a->args) collectExprIdents(x.valeur, idents); return; }
    if (auto ix = std::dynamic_pointer_cast<IndexExpr>(e)) { collectExprIdents(ix->cible, idents); collectExprIdents(ix->indice, idents); return; }
    if (auto sl = std::dynamic_pointer_cast<SliceExpr>(e)) { collectExprIdents(sl->cible, idents); collectExprIdents(sl->debut, idents); collectExprIdents(sl->fin, idents); collectExprIdents(sl->pas, idents); return; }
    if (auto m = std::dynamic_pointer_cast<MembreExpr>(e)) { collectExprIdents(m->objet, idents); return; }
    if (auto sup = std::dynamic_pointer_cast<SuperExpr>(e)) { for (const auto& x : sup->args) collectExprIdents(x.valeur, idents); return; }
    if (auto ter = std::dynamic_pointer_cast<TernaireExpr>(e)) { collectExprIdents(ter->condition, idents); collectExprIdents(ter->siVrai, idents); collectExprIdents(ter->siFaux, idents); return; }
    if (auto att = std::dynamic_pointer_cast<AttendreExpr>(e)) { collectExprIdents(att->valeur, idents); return; }
    if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(e)) {
        std::unordered_set<std::string> innerFree, innerBound;
        for (const auto& p : lam->params) innerBound.insert(p.nom);
        if (lam->exprCorps) {
            collectExprIdents(lam->exprCorps, innerFree);
        } else {
            collectStmtFreeIdents(lam->blocCorps, innerFree, innerBound);
        }
        for (const auto& name : innerFree) {
            if (!innerBound.count(name)) idents.insert(name);
        }
    }
}

void IRBuilder::collectStmtFreeIdents(const std::vector<StmtPtr>& stmts,
                                      std::unordered_set<std::string>& freeOut,
                                      std::unordered_set<std::string>& bound) {
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(s)) {
            collectExprIdents(vd->valeur, freeOut);
            if (!vd->destructuration.empty()) for (const auto& n : vd->destructuration) bound.insert(n);
            else bound.insert(vd->nom);
        } else if (auto as = std::dynamic_pointer_cast<AssignStmt>(s)) {
            collectExprIdents(as->cible, freeOut);
            collectExprIdents(as->valeur, freeOut);
        } else if (auto es = std::dynamic_pointer_cast<ExprStmt>(s)) {
            collectExprIdents(es->expr, freeOut);
        } else if (auto si = std::dynamic_pointer_cast<SiStmt>(s)) {
            for (const auto& br : si->branches) { collectExprIdents(br.condition, freeOut); collectStmtFreeIdents(br.corps, freeOut, bound); }
            collectStmtFreeIdents(si->sinonCorps, freeOut, bound);
        } else if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(s)) {
            collectExprIdents(rep->fois, freeOut); collectStmtFreeIdents(rep->corps, freeOut, bound);
        } else if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(s)) {
            collectExprIdents(tq->condition, freeOut); collectStmtFreeIdents(tq->corps, freeOut, bound);
        } else if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(s)) {
            collectExprIdents(pd->iterable, freeOut);
            auto b2 = bound;
            if (!pd->destructuration.empty()) for (const auto& n : pd->destructuration) b2.insert(n);
            else b2.insert(pd->variable);
            collectStmtFreeIdents(pd->corps, freeOut, b2);
        } else if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(s)) {
            collectExprIdents(pc->debut, freeOut); collectExprIdents(pc->fin, freeOut); collectExprIdents(pc->pas, freeOut);
            auto b2 = bound; b2.insert(pc->variable);
            collectStmtFreeIdents(pc->corps, freeOut, b2);
        } else if (auto sel = std::dynamic_pointer_cast<SelonStmt>(s)) {
            collectExprIdents(sel->sujet, freeOut);
            for (const auto& cas : sel->cas) {
                auto b2 = bound;
                for (const auto& m : cas.motifs) collectExprIdents(m, freeOut);
                for (const auto& p : cas.motifsAvances) {
                    if (p.expr) collectExprIdents(p.expr, freeOut);
                    for (const auto& bn : p.bindings) if (bn != "_") b2.insert(bn);
                }
                if (cas.garde) collectExprIdents(cas.garde, freeOut);
                collectStmtFreeIdents(cas.corps, freeOut, b2);
            }
            collectStmtFreeIdents(sel->defautCorps, freeOut, bound);
        } else if (auto tst = std::dynamic_pointer_cast<TesterStmt>(s)) {
            collectStmtFreeIdents(tst->corps, freeOut, bound);
        } else if (auto ver = std::dynamic_pointer_cast<VerifierStmt>(s)) {
            collectExprIdents(ver->condition, freeOut);
            collectExprIdents(ver->message, freeOut);
        } else if (auto av = std::dynamic_pointer_cast<AvecStmt>(s)) {
            collectExprIdents(av->ressource, freeOut);
            auto b2 = bound; b2.insert(av->variable);
            collectStmtFreeIdents(av->corps, freeOut, b2);
        } else if (auto ret = std::dynamic_pointer_cast<RetournerStmt>(s)) {
            collectExprIdents(ret->valeur, freeOut);
        } else if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
            bound.insert(fn->nom);
            std::unordered_set<std::string> fb = bound;
            for (const auto& p : fn->params) fb.insert(p.nom);
            collectStmtFreeIdents(fn->corps, freeOut, fb);
        } else if (auto ess = std::dynamic_pointer_cast<EssayerStmt>(s)) {
            collectStmtFreeIdents(ess->corps, freeOut, bound);
            for (const auto& cl : ess->attrapers) {
                auto b2 = bound; if (!cl.variable.empty()) b2.insert(cl.variable);
                collectStmtFreeIdents(cl.corps, freeOut, b2);
            }
            collectStmtFreeIdents(ess->enfinCorps, freeOut, bound);
        } else if (auto lev = std::dynamic_pointer_cast<LeverStmt>(s)) {
            collectExprIdents(lev->expression, freeOut);
        }
    }
}

void IRBuilder::collectCapturedVars(const std::vector<StmtPtr>& stmts,
                                    const std::unordered_set<std::string>& localSet,
                                    std::unordered_set<std::string>& outCaptured) {
    // Find any lambda or nested function inside `stmts` and check what names from `localSet` it references.
    std::function<void(const ExprPtr&)> scanExpr = [&](const ExprPtr& e) {
        if (!e) return;
        if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(e)) {
            std::unordered_set<std::string> fset, bset;
            for (const auto& p : lam->params) bset.insert(p.nom);
            if (lam->exprCorps) collectExprIdents(lam->exprCorps, fset);
            else collectStmtFreeIdents(lam->blocCorps, fset, bset);
            for (const auto& n : fset) if (!bset.count(n) && localSet.count(n)) outCaptured.insert(n);
            return;
        }
        if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(e)) for (const auto& p : ft->parties) scanExpr(p);
        else if (auto l = std::dynamic_pointer_cast<ListeExpr>(e)) for (const auto& x : l->elements) scanExpr(x);
        else if (auto d = std::dynamic_pointer_cast<DicoExpr>(e)) for (const auto& kv : d->paires) { scanExpr(kv.first); scanExpr(kv.second); }
        else if (auto t = std::dynamic_pointer_cast<TupleExpr>(e)) for (const auto& x : t->elements) scanExpr(x);
        else if (auto s = std::dynamic_pointer_cast<EnsembleExpr>(e)) for (const auto& x : s->elements) scanExpr(x);
        else if (auto u = std::dynamic_pointer_cast<UnaExpr>(e)) scanExpr(u->operande);
        else if (auto b = std::dynamic_pointer_cast<BinExpr>(e)) { scanExpr(b->gauche); scanExpr(b->droite); }
        else if (auto a = std::dynamic_pointer_cast<AppelExpr>(e)) { scanExpr(a->cible); for (const auto& x : a->args) scanExpr(x.valeur); }
        else if (auto ix = std::dynamic_pointer_cast<IndexExpr>(e)) { scanExpr(ix->cible); scanExpr(ix->indice); }
        else if (auto sl = std::dynamic_pointer_cast<SliceExpr>(e)) { scanExpr(sl->cible); scanExpr(sl->debut); scanExpr(sl->fin); scanExpr(sl->pas); }
        else if (auto m = std::dynamic_pointer_cast<MembreExpr>(e)) scanExpr(m->objet);
        else if (auto ter = std::dynamic_pointer_cast<TernaireExpr>(e)) { scanExpr(ter->condition); scanExpr(ter->siVrai); scanExpr(ter->siFaux); }
        else if (auto att = std::dynamic_pointer_cast<AttendreExpr>(e)) scanExpr(att->valeur);
    };
    std::function<void(const std::vector<StmtPtr>&)> scanStmts = [&](const std::vector<StmtPtr>& ss) {
        for (const auto& s : ss) {
            if (!s) continue;
            if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(s)) scanExpr(vd->valeur);
            else if (auto as = std::dynamic_pointer_cast<AssignStmt>(s)) { scanExpr(as->cible); scanExpr(as->valeur); }
            else if (auto es = std::dynamic_pointer_cast<ExprStmt>(s)) scanExpr(es->expr);
            else if (auto si = std::dynamic_pointer_cast<SiStmt>(s)) { for (const auto& br : si->branches) { scanExpr(br.condition); scanStmts(br.corps); } scanStmts(si->sinonCorps); }
            else if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(s)) { scanExpr(rep->fois); scanStmts(rep->corps); }
            else if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(s)) { scanExpr(tq->condition); scanStmts(tq->corps); }
            else if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(s)) { scanExpr(pd->iterable); scanStmts(pd->corps); }
            else if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(s)) { scanExpr(pc->debut); scanExpr(pc->fin); scanExpr(pc->pas); scanStmts(pc->corps); }
            else if (auto sel = std::dynamic_pointer_cast<SelonStmt>(s)) { scanExpr(sel->sujet); for (const auto& cas : sel->cas) scanStmts(cas.corps); scanStmts(sel->defautCorps); }
            else if (auto ret = std::dynamic_pointer_cast<RetournerStmt>(s)) scanExpr(ret->valeur);
            else if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
                std::unordered_set<std::string> fset, bset;
                for (const auto& p : fn->params) bset.insert(p.nom);
                collectStmtFreeIdents(fn->corps, fset, bset);
                for (const auto& n : fset) if (!bset.count(n) && localSet.count(n)) outCaptured.insert(n);
            } else if (auto ess = std::dynamic_pointer_cast<EssayerStmt>(s)) {
                scanStmts(ess->corps);
                for (const auto& cl : ess->attrapers) scanStmts(cl.corps);
                scanStmts(ess->enfinCorps);
            } else if (auto lev = std::dynamic_pointer_cast<LeverStmt>(s)) scanExpr(lev->expression);
        }
    };
    scanStmts(stmts);
}

// ============================================================================
// Module & Program Compilation
// ============================================================================

IRModule IRBuilder::construireProgramme(const Programme& prog) {
    LoadedModule lm;
    lm.nom = "__principal__";
    lm.chemin = prog.fichier;
    lm.ast = prog;
    return construire({lm});
}

IRModule IRBuilder::construire(const std::vector<LoadedModule>& modules) {
    mod_ = IRModule{};
    ctxStack_.clear();
    globals_.clear();
    topFuncs_.clear();
    moduleExportGlobals_.clear();
    structFieldOrder_.clear();
    classNames_.clear();
    enumVariants_.clear();
    lambdaCounter_ = 0;

    // Create entry function __hexal_main
    IRFunc mainFn;
    mainFn.nom = "__hexal_main";
    mainFn.nomAffiche = "<principal>";
    mainFn.fichier = modules.empty() ? "<source>" : modules.back().chemin;
    mod_.functions.push_back(std::move(mainFn));
    mod_.entryFuncIdx = 0;

    FuncCtx mainCtx;
    mainCtx.funcIdx = 0;
    mainCtx.fichier = modules.empty() ? "<source>" : modules.back().chemin;
    mainCtx.scopes.emplace_back();
    ctxStack_.push_back(std::move(mainCtx));

    // Compile each loaded module in dependency order
    for (size_t mi = 0; mi < modules.size(); ++mi) {
        const auto& lm = modules[mi];
        bool isEntry = (mi + 1 == modules.size());
        std::string prefix = isEntry ? "" : (lm.nom + "__");

        // Fresh module scope for top-level bindings of this module
        ctxStack_[0].scopes.clear();
        ctxStack_[0].scopes.emplace_back();
        ctxStack_[0].fichier = lm.chemin;
        ctxStack_[0].lastLine = -1;

        // Pre-allocate globals for all top-level functions, classes, structs, enums, vars in this module
        for (const auto& s : lm.ast.instructions) {
            if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
                int gidx = allocGlobal(prefix + fn->nom);
                int fidx = static_cast<int>(mod_.functions.size());
                IRFunc irf;
                irf.nom = "fn_" + prefix + fn->nom;
                irf.nomAffiche = fn->nom;
                irf.fichier = lm.chemin;
                irf.ligneDebut = fn->loc.ligne;
                for (const auto& p : fn->params) irf.paramNoms.push_back(p.nom);
                mod_.functions.push_back(std::move(irf));

                FuncSigInfo sig;
                sig.funcIdx = fidx;
                for (const auto& p : fn->params) { sig.paramNoms.push_back(p.nom); sig.defauts.push_back(p.defaut); }
                topFuncs_[prefix + fn->nom] = sig;

                VarBinding vb{true, false, false, gidx};
                ctxStack_[0].scopes.front()[fn->nom] = vb;
                if (!isEntry) moduleExportGlobals_[lm.nom][fn->nom] = gidx;
            } else if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(s)) {
                if (vd->destructuration.empty()) {
                    int gidx = allocGlobal(prefix + vd->nom);
                    ctxStack_[0].scopes.front()[vd->nom] = {true, false, false, gidx};
                    if (!isEntry) moduleExportGlobals_[lm.nom][vd->nom] = gidx;
                } else {
                    for (const auto& dn : vd->destructuration) {
                        int gidx = allocGlobal(prefix + dn);
                        ctxStack_[0].scopes.front()[dn] = {true, false, false, gidx};
                        if (!isEntry) moduleExportGlobals_[lm.nom][dn] = gidx;
                    }
                }
            } else if (auto en = std::dynamic_pointer_cast<EnumerationStmt>(s)) {
                int gidx = allocGlobal(prefix + en->nom);
                ctxStack_[0].scopes.front()[en->nom] = {true, false, false, gidx};
                if (!isEntry) moduleExportGlobals_[lm.nom][en->nom] = gidx;
            } else if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(s)) {
                classNames_.insert(cl->nom);
                int gidx = allocGlobal(prefix + cl->nom);
                ctxStack_[0].scopes.front()[cl->nom] = {true, false, false, gidx};
                if (!isEntry) moduleExportGlobals_[lm.nom][cl->nom] = gidx;
            } else if (auto st = std::dynamic_pointer_cast<StructureStmt>(s)) {
                classNames_.insert(st->nom);
                int gidx = allocGlobal(prefix + st->nom);
                ctxStack_[0].scopes.front()[st->nom] = {true, false, false, gidx};
                if (!isEntry) moduleExportGlobals_[lm.nom][st->nom] = gidx;
            }
        }

        // Emit all top-level statements of this module
        for (const auto& s : lm.ast.instructions) {
            if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
                // Compile pre-registered top-level function body
                int fidx = topFuncs_[prefix + fn->nom].funcIdx;
                int gidx = ctxStack_[0].scopes.front()[fn->nom].slot;

                FuncCtx fctx;
                fctx.funcIdx = fidx;
                fctx.fichier = lm.chemin;
                fctx.scopes.emplace_back();

                // Detect local variables captured by inner lambdas
                std::unordered_set<std::string> localNames;
                for (const auto& p : fn->params) localNames.insert(p.nom);
                std::function<void(const std::vector<StmtPtr>&)> gatherLocals = [&](const std::vector<StmtPtr>& ss) {
                    for (const auto& st : ss) {
                        if (auto v = std::dynamic_pointer_cast<VarDeclStmt>(st)) {
                            if (v->destructuration.empty()) localNames.insert(v->nom);
                            else for (const auto& n : v->destructuration) localNames.insert(n);
                        } else if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(st)) {
                            if (pd->destructuration.empty()) localNames.insert(pd->variable);
                            gatherLocals(pd->corps);
                        } else if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(st)) {
                            localNames.insert(pc->variable); gatherLocals(pc->corps);
                        } else if (auto si = std::dynamic_pointer_cast<SiStmt>(st)) {
                            for (const auto& br : si->branches) gatherLocals(br.corps);
                            gatherLocals(si->sinonCorps);
                        } else if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(st)) gatherLocals(tq->corps);
                        else if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(st)) gatherLocals(rep->corps);
                    }
                };
                gatherLocals(fn->corps);
                collectCapturedVars(fn->corps, localNames, fctx.capturedLocals);

                ctxStack_.push_back(std::move(fctx));

                // Bind parameters (handling default values!)
                int argcReg = -1;
                std::vector<int> asyncArgRegs;
                for (size_t i = 0; i < fn->params.size(); ++i) {
                    const auto& p = fn->params[i];
                    int preg = curFn().newReg();
                    if (p.defaut) {
                        if (argcReg < 0) {
                            argcReg = curFn().newReg();
                            IRInst ac; ac.op = IROp::ARG_COUNT; ac.dst = argcReg;
                            curFn().emit(ac);
                        }
                        int idxReg = curFn().newReg();
                        IRInst ci; ci.op = IROp::CONST_INT; ci.dst = idxReg; ci.immI = static_cast<int64_t>(i);
                        curFn().emit(ci);
                        int cmpReg = curFn().newReg();
                        IRInst cmp; cmp.op = IROp::GT; cmp.dst = cmpReg; cmp.a = argcReg; cmp.b = idxReg;
                        curFn().emit(cmp);
                        int lblDef = curFn().newLabel();
                        int lblDone = curFn().newLabel();
                        IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = cmpReg; jf.labelId = lblDef;
                        curFn().emit(jf);
                        IRInst la; la.op = IROp::LOAD_ARG; la.dst = preg; la.immI = static_cast<int64_t>(i);
                        curFn().emit(la);
                        IRInst jd; jd.op = IROp::JMP; jd.labelId = lblDone;
                        curFn().emit(jd);
                        IRInst ld; ld.op = IROp::LABEL; ld.labelId = lblDef;
                        curFn().emit(ld);
                        int defR = emitExpr(p.defaut);
                        IRInst mv; mv.op = IROp::MOV; mv.dst = preg; mv.a = defR;
                        curFn().emit(mv);
                        IRInst le; le.op = IROp::LABEL; le.labelId = lblDone;
                        curFn().emit(le);
                    } else {
                        IRInst la; la.op = IROp::LOAD_ARG; la.dst = preg; la.immI = static_cast<int64_t>(i);
                        curFn().emit(la);
                    }
                    asyncArgRegs.push_back(preg);
                    if (curCtx().capturedLocals.count(p.nom)) {
                        int cellR = curFn().newReg();
                        IRInst mc; mc.op = IROp::MAKE_CELL; mc.dst = cellR; mc.a = preg;
                        curFn().emit(mc);
                        curCtx().scopes.back()[p.nom] = {false, false, true, cellR};
                        curFn().regNames[cellR] = p.nom;
                        curFn().regIsCell[cellR] = true;
                    } else {
                        curCtx().scopes.back()[p.nom] = {false, false, false, preg};
                        curFn().regNames[preg] = p.nom;
                    }
                }

                if (fn->estAsynchrone) {
                    // Compile body into a background worker function and launch via concurrence.lancer
                    std::vector<int> innerCaps;
                    std::vector<ParamDecl> plainParams = fn->params;
                    for (auto& pp : plainParams) pp.defaut = nullptr;
                    int bodyIdx = compileFunctionBody("async_" + prefix + fn->nom + "_" + std::to_string(lambdaCounter_++),
                                                      fn->nom, lm.chemin, fn->loc.ligne,
                                                      plainParams, fn->corps, nullptr, false, "", innerCaps, false);
                    int innerCl = curFn().newReg();
                    IRInst imc; imc.op = IROp::MAKE_CLOSURE; imc.dst = innerCl; imc.funcIdx = bodyIdx;
                    imc.strIdx = mod_.internString(fn->nom);
                    imc.immI = static_cast<int64_t>(plainParams.size());
                    imc.regs = std::move(innerCaps);
                    curFn().emit(imc);

                    int concR = curFn().newReg();
                    IRInst ls; ls.op = IROp::LOAD_STDLIB; ls.dst = concR; ls.strIdx = mod_.internString("concurrence");
                    curFn().emit(ls);

                    std::vector<int> callRegs;
                    callRegs.push_back(innerCl);
                    for (int ar : asyncArgRegs) callRegs.push_back(ar);
                    int taskR = curFn().newReg();
                    IRInst cm; cm.op = IROp::CALL_METHOD; cm.dst = taskR; cm.a = concR;
                    cm.strIdx = mod_.internString("lancer");
                    cm.regs = std::move(callRegs);
                    curFn().emit(cm);

                    IRInst rt; rt.op = IROp::RET; rt.a = taskR;
                    curFn().emit(rt);
                } else {
                    emitBlock(fn->corps);

                    // Implicit `retourner nul`
                    int nulR = curFn().newReg();
                    IRInst cn; cn.op = IROp::CONST_NUL; cn.dst = nulR;
                    curFn().emit(cn);
                    IRInst rt; rt.op = IROp::RET; rt.a = nulR;
                    curFn().emit(rt);
                }

                ctxStack_.pop_back();

                // Store closure into global slot so function is first-class
                int clReg = curFn().newReg();
                IRInst mc;
                mc.op = IROp::MAKE_CLOSURE;
                mc.dst = clReg;
                mc.funcIdx = fidx;
                mc.strIdx = mod_.internString(fn->nom);
                mc.immI = static_cast<int64_t>(fn->params.size());
                curFn().emit(mc);
                IRInst sg; sg.op = IROp::STORE_GLOBAL; sg.immI = gidx; sg.a = clReg;
                curFn().emit(sg);
            } else {
                emitStmt(s);
            }
        }

        // If this is a non-entry user module, build a module object containing its exports
        if (!isEntry) {
            std::string modClassName = "__mod_" + lm.nom;
            IRInst rc;
            rc.op = IROp::REG_CLASS;
            rc.strIdx = mod_.internString(modClassName);
            rc.strIdx2 = mod_.internString("");
            rc.immI = 0;
            curFn().emit(rc);

            int modObjR = curFn().newReg();
            IRInst mk;
            mk.op = IROp::CALL_BUILTIN;
            mk.dst = modObjR;
            mk.strIdx = mod_.internString(modClassName);
            curFn().emit(mk);

            for (const auto& kv : moduleExportGlobals_[lm.nom]) {
                int valR = curFn().newReg();
                IRInst lg; lg.op = IROp::LOAD_GLOBAL; lg.dst = valR; lg.immI = kv.second;
                curFn().emit(lg);
                IRInst as; as.op = IROp::ATTR_SET; as.a = modObjR; as.strIdx = mod_.internString(kv.first); as.b = valR;
                curFn().emit(as);
            }
            int modGlobal = allocGlobal("__module_obj::" + lm.nom);
            IRInst sg; sg.op = IROp::STORE_GLOBAL; sg.immI = modGlobal; sg.a = modObjR;
            curFn().emit(sg);
        }
    }

    int nulR = curFn().newReg();
    IRInst cn; cn.op = IROp::CONST_NUL; cn.dst = nulR;
    curFn().emit(cn);
    IRInst ret; ret.op = IROp::RET; ret.a = nulR;
    curFn().emit(ret);

    return mod_;
}

int IRBuilder::compileFunctionBody(const std::string& internalName, const std::string& displayName,
                                   const std::string& fichier, int startLine,
                                   const std::vector<ParamDecl>& params, const std::vector<StmtPtr>& body,
                                   ExprPtr exprBody, bool estMethode, const std::string& classeNom,
                                   std::vector<int>& outCaptureRegs, bool estAsynchrone) {
    int fidx = static_cast<int>(mod_.functions.size());
    IRFunc irf;
    irf.nom = internalName;
    irf.nomAffiche = displayName;
    irf.fichier = fichier;
    irf.ligneDebut = startLine;
    if (estMethode) irf.paramNoms.push_back("moi");
    for (const auto& p : params) irf.paramNoms.push_back(p.nom);
    mod_.functions.push_back(std::move(irf));

    FuncCtx fctx;
    fctx.funcIdx = fidx;
    fctx.fichier = fichier;
    fctx.classeCourante = classeNom;
    fctx.scopes.emplace_back();

    std::unordered_set<std::string> localNames;
    if (estMethode) localNames.insert("moi");
    for (const auto& p : params) localNames.insert(p.nom);
    if (!body.empty() && !estAsynchrone) {
        for (const auto& st : body) {
            if (auto v = std::dynamic_pointer_cast<VarDeclStmt>(st)) {
                if (v->destructuration.empty()) localNames.insert(v->nom);
            }
        }
        collectCapturedVars(body, localNames, fctx.capturedLocals);
    }

    ctxStack_.push_back(std::move(fctx));

    int argOffset = 0;
    std::vector<int> asyncArgRegs;
    if (estMethode) {
        int selfR = curFn().newReg();
        IRInst la; la.op = IROp::LOAD_ARG; la.dst = selfR; la.immI = 0;
        curFn().emit(la);
        asyncArgRegs.push_back(selfR);
        if (curCtx().capturedLocals.count("moi")) {
            int cellR = curFn().newReg();
            IRInst mc; mc.op = IROp::MAKE_CELL; mc.dst = cellR; mc.a = selfR;
            curFn().emit(mc);
            curCtx().scopes.back()["moi"] = {false, false, true, cellR};
            curFn().regNames[cellR] = "moi";
            curFn().regIsCell[cellR] = true;
        } else {
            curCtx().scopes.back()["moi"] = {false, false, false, selfR};
            curFn().regNames[selfR] = "moi";
        }
        argOffset = 1;
    }

    int argcReg = -1;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto& p = params[i];
        int preg = curFn().newReg();
        int aidx = static_cast<int>(i) + argOffset;
        if (p.defaut) {
            if (argcReg < 0) {
                argcReg = curFn().newReg();
                IRInst ac; ac.op = IROp::ARG_COUNT; ac.dst = argcReg;
                curFn().emit(ac);
            }
            int idxReg = curFn().newReg();
            IRInst ci; ci.op = IROp::CONST_INT; ci.dst = idxReg; ci.immI = aidx;
            curFn().emit(ci);
            int cmpReg = curFn().newReg();
            IRInst cmp; cmp.op = IROp::GT; cmp.dst = cmpReg; cmp.a = argcReg; cmp.b = idxReg;
            curFn().emit(cmp);
            int lblDef = curFn().newLabel();
            int lblDone = curFn().newLabel();
            IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = cmpReg; jf.labelId = lblDef;
            curFn().emit(jf);
            IRInst la; la.op = IROp::LOAD_ARG; la.dst = preg; la.immI = aidx;
            curFn().emit(la);
            IRInst jd; jd.op = IROp::JMP; jd.labelId = lblDone;
            curFn().emit(jd);
            IRInst ld; ld.op = IROp::LABEL; ld.labelId = lblDef;
            curFn().emit(ld);
            int defR = emitExpr(p.defaut);
            IRInst mv; mv.op = IROp::MOV; mv.dst = preg; mv.a = defR;
            curFn().emit(mv);
            IRInst le; le.op = IROp::LABEL; le.labelId = lblDone;
            curFn().emit(le);
        } else {
            IRInst la; la.op = IROp::LOAD_ARG; la.dst = preg; la.immI = aidx;
            curFn().emit(la);
        }
        asyncArgRegs.push_back(preg);
        if (curCtx().capturedLocals.count(p.nom)) {
            int cellR = curFn().newReg();
            IRInst mc; mc.op = IROp::MAKE_CELL; mc.dst = cellR; mc.a = preg;
            curFn().emit(mc);
            curCtx().scopes.back()[p.nom] = {false, false, true, cellR};
            curFn().regNames[cellR] = p.nom;
            curFn().regIsCell[cellR] = true;
        } else {
            curCtx().scopes.back()[p.nom] = {false, false, false, preg};
            curFn().regNames[preg] = p.nom;
        }
    }

    if (estAsynchrone) {
        std::vector<int> innerCaps;
        std::vector<ParamDecl> plainParams = params;
        for (auto& pp : plainParams) pp.defaut = nullptr;
        int bodyIdx = compileFunctionBody(internalName + "_corps", displayName, fichier, startLine,
                                          plainParams, body, exprBody, estMethode, classeNom, innerCaps, false);
        int innerCl = curFn().newReg();
        IRInst imc; imc.op = IROp::MAKE_CLOSURE; imc.dst = innerCl; imc.funcIdx = bodyIdx;
        imc.strIdx = mod_.internString(displayName);
        imc.immI = static_cast<int64_t>(plainParams.size() + (estMethode ? 1 : 0));
        imc.regs = std::move(innerCaps);
        curFn().emit(imc);

        int concR = curFn().newReg();
        IRInst ls; ls.op = IROp::LOAD_STDLIB; ls.dst = concR; ls.strIdx = mod_.internString("concurrence");
        curFn().emit(ls);

        std::vector<int> callRegs;
        callRegs.push_back(innerCl);
        for (int ar : asyncArgRegs) callRegs.push_back(ar);
        int taskR = curFn().newReg();
        IRInst cm; cm.op = IROp::CALL_METHOD; cm.dst = taskR; cm.a = concR;
        cm.strIdx = mod_.internString("lancer");
        cm.regs = std::move(callRegs);
        curFn().emit(cm);

        IRInst ret; ret.op = IROp::RET; ret.a = taskR;
        curFn().emit(ret);
    } else if (exprBody) {
        int r = emitExpr(exprBody);
        IRInst ret; ret.op = IROp::RET; ret.a = r;
        curFn().emit(ret);
    } else {
        emitBlock(body);
        int nulR = curFn().newReg();
        IRInst cn; cn.op = IROp::CONST_NUL; cn.dst = nulR;
        curFn().emit(cn);
        IRInst ret; ret.op = IROp::RET; ret.a = nulR;
        curFn().emit(ret);
    }

    std::vector<std::string> neededCaps = curCtx().captures;
    ctxStack_.pop_back();

    // Resolve each captured variable in the ENCLOSING function context
    outCaptureRegs.clear();
    for (const auto& cname : neededCaps) {
        VarBinding* outerB = resolveVar(cname);
        if (outerB && outerB->isCell && !outerB->isCapture) {
            outCaptureRegs.push_back(outerB->slot);
        } else if (outerB && outerB->isCapture) {
            int capR = curFn().newReg();
            IRInst lc; lc.op = IROp::LOAD_CAPTURE; lc.dst = capR; lc.immI = outerB->slot;
            curFn().emit(lc);
            outCaptureRegs.push_back(capR);
        } else {
            int valR = emitLoadVar(cname);
            int cellR = curFn().newReg();
            IRInst mc; mc.op = IROp::MAKE_CELL; mc.dst = cellR; mc.a = valR;
            curFn().emit(mc);
            outCaptureRegs.push_back(cellR);
        }
    }

    return fidx;
}

void IRBuilder::emitStoreVar(const std::string& name, int valReg) {
    VarBinding* b = resolveVar(name);
    if (!b) return;
    if (b->isGlobal) {
        IRInst sg; sg.op = IROp::STORE_GLOBAL; sg.immI = b->slot; sg.a = valReg;
        curFn().emit(sg);
    } else if (b->isCapture) {
        int cellR = curFn().newReg();
        IRInst lc; lc.op = IROp::LOAD_CAPTURE; lc.dst = cellR; lc.immI = b->slot;
        curFn().emit(lc);
        IRInst cs; cs.op = IROp::CELL_SET; cs.a = cellR; cs.b = valReg;
        curFn().emit(cs);
    } else if (b->isCell) {
        IRInst cs; cs.op = IROp::CELL_SET; cs.a = b->slot; cs.b = valReg;
        curFn().emit(cs);
    } else {
        IRInst mv; mv.op = IROp::MOV; mv.dst = b->slot; mv.a = valReg;
        curFn().emit(mv);
    }
}

int IRBuilder::emitLoadVar(const std::string& name) {
    VarBinding* b = resolveVar(name);
    int dst = curFn().newReg();
    if (!b) {
        IRInst cn; cn.op = IROp::CONST_NUL; cn.dst = dst;
        curFn().emit(cn);
        return dst;
    }
    if (b->isGlobal) {
        IRInst lg; lg.op = IROp::LOAD_GLOBAL; lg.dst = dst; lg.immI = b->slot;
        curFn().emit(lg);
    } else if (b->isCapture) {
        int cellR = curFn().newReg();
        IRInst lc; lc.op = IROp::LOAD_CAPTURE; lc.dst = cellR; lc.immI = b->slot;
        curFn().emit(lc);
        IRInst cg; cg.op = IROp::CELL_GET; cg.dst = dst; cg.a = cellR;
        curFn().emit(cg);
    } else if (b->isCell) {
        IRInst cg; cg.op = IROp::CELL_GET; cg.dst = dst; cg.a = b->slot;
        curFn().emit(cg);
    } else {
        IRInst mv; mv.op = IROp::MOV; mv.dst = dst; mv.a = b->slot;
        curFn().emit(mv);
    }
    return dst;
}

int IRBuilder::emitCompoundOp(AssignOp op, int lhsReg, int rhsReg) {
    if (op == AssignOp::Egal) return rhsReg;
    int dst = curFn().newReg();
    IRInst ins;
    ins.dst = dst; ins.a = lhsReg; ins.b = rhsReg;
    switch (op) {
        case AssignOp::PlusEgal: ins.op = IROp::ADD; break;
        case AssignOp::MoinsEgal: ins.op = IROp::SUB; break;
        case AssignOp::EtoileEgal: ins.op = IROp::MUL; break;
        case AssignOp::BarreEgal: ins.op = IROp::DIV; break;
        case AssignOp::BarreBarreEgal: ins.op = IROp::FLOORDIV; break;
        case AssignOp::PourcentEgal: ins.op = IROp::MOD; break;
        case AssignOp::EtoileEtoileEgal: ins.op = IROp::POW; break;
        default: ins.op = IROp::ADD; break;
    }
    curFn().emit(ins);
    return dst;
}

void IRBuilder::emitBlock(const std::vector<StmtPtr>& stmts) {
    for (const auto& s : stmts) emitStmt(s);
}

void IRBuilder::emitStmt(const StmtPtr& stmt) {
    if (!stmt) return;
    setLine(stmt->loc.ligne);

    if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(stmt)) {
        int valR = emitExpr(vd->valeur);
        bool isTopLevel = (ctxStack_.size() == 1 && curCtx().scopes.size() == 1);
        if (!vd->destructuration.empty()) {
            for (size_t i = 0; i < vd->destructuration.size(); ++i) {
                int idxR = curFn().newReg();
                IRInst ci; ci.op = IROp::CONST_INT; ci.dst = idxR; ci.immI = static_cast<int64_t>(i);
                curFn().emit(ci);
                int elemR = curFn().newReg();
                IRInst ig; ig.op = IROp::INDEX_GET; ig.dst = elemR; ig.a = valR; ig.b = idxR;
                curFn().emit(ig);
                const std::string& dn = vd->destructuration[i];
                if (isTopLevel && curCtx().scopes.front().count(dn)) {
                    emitStoreVar(dn, elemR);
                } else {
                    int reg = curFn().newReg();
                    IRInst mv; mv.op = IROp::MOV; mv.dst = reg; mv.a = elemR;
                    curFn().emit(mv);
                    curCtx().scopes.back()[dn] = {false, false, false, reg};
                }
            }
            return;
        }
        if (isTopLevel && curCtx().scopes.front().count(vd->nom)) {
            emitStoreVar(vd->nom, valR);
        } else if (curCtx().capturedLocals.count(vd->nom)) {
            int cellR = curFn().newReg();
            IRInst mc; mc.op = IROp::MAKE_CELL; mc.dst = cellR; mc.a = valR;
            curFn().emit(mc);
            curCtx().scopes.back()[vd->nom] = {false, false, true, cellR};
            curFn().regNames[cellR] = vd->nom;
            curFn().regIsCell[cellR] = true;
        } else {
            int reg = curFn().newReg();
            IRInst mv; mv.op = IROp::MOV; mv.dst = reg; mv.a = valR;
            curFn().emit(mv);
            curCtx().scopes.back()[vd->nom] = {false, false, false, reg};
            curFn().regNames[reg] = vd->nom;
        }
        return;
    }

    if (auto as = std::dynamic_pointer_cast<AssignStmt>(stmt)) {
        if (auto id = std::dynamic_pointer_cast<IdentExpr>(as->cible)) {
            int rhs = emitExpr(as->valeur);
            if (as->op != AssignOp::Egal) {
                int cur = emitLoadVar(id->nom);
                rhs = emitCompoundOp(as->op, cur, rhs);
            }
            emitStoreVar(id->nom, rhs);
        } else if (auto ix = std::dynamic_pointer_cast<IndexExpr>(as->cible)) {
            int tgt = emitExpr(ix->cible);
            int idx = emitExpr(ix->indice);
            int rhs = emitExpr(as->valeur);
            if (as->op != AssignOp::Egal) {
                int cur = curFn().newReg();
                IRInst ig; ig.op = IROp::INDEX_GET; ig.dst = cur; ig.a = tgt; ig.b = idx;
                curFn().emit(ig);
                rhs = emitCompoundOp(as->op, cur, rhs);
            }
            IRInst is; is.op = IROp::INDEX_SET; is.a = tgt; is.b = idx; is.c = rhs;
            curFn().emit(is);
        } else if (auto mem = std::dynamic_pointer_cast<MembreExpr>(as->cible)) {
            int obj = emitExpr(mem->objet);
            int rhs = emitExpr(as->valeur);
            int sidx = mod_.internString(mem->membre);
            if (as->op != AssignOp::Egal) {
                int cur = curFn().newReg();
                IRInst ag; ag.op = IROp::ATTR_GET; ag.dst = cur; ag.a = obj; ag.strIdx = sidx;
                curFn().emit(ag);
                rhs = emitCompoundOp(as->op, cur, rhs);
            }
            IRInst aset; aset.op = IROp::ATTR_SET; aset.a = obj; aset.b = rhs; aset.strIdx = sidx;
            curFn().emit(aset);
        }
        return;
    }

    if (auto es = std::dynamic_pointer_cast<ExprStmt>(stmt)) {
        (void)emitExpr(es->expr);
        return;
    }

    if (auto si = std::dynamic_pointer_cast<SiStmt>(stmt)) {
        int endLabel = curFn().newLabel();
        for (const auto& br : si->branches) {
            int nextLabel = curFn().newLabel();
            int condR = emitExpr(br.condition);
            IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = condR; jf.labelId = nextLabel;
            curFn().emit(jf);
            pushScope();
            emitBlock(br.corps);
            popScope();
            IRInst je; je.op = IROp::JMP; je.labelId = endLabel;
            curFn().emit(je);
            IRInst ln; ln.op = IROp::LABEL; ln.labelId = nextLabel;
            curFn().emit(ln);
        }
        if (!si->sinonCorps.empty()) {
            pushScope();
            emitBlock(si->sinonCorps);
            popScope();
        }
        IRInst le; le.op = IROp::LABEL; le.labelId = endLabel;
        curFn().emit(le);
        return;
    }

    if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(stmt)) {
        int countR = emitExpr(rep->fois);
        int idxR = curFn().newReg();
        IRInst z; z.op = IROp::CONST_INT; z.dst = idxR; z.immI = 0;
        curFn().emit(z);
        int oneR = curFn().newReg();
        IRInst o; o.op = IROp::CONST_INT; o.dst = oneR; o.immI = 1;
        curFn().emit(o);

        int condLbl = curFn().newLabel();
        int stepLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();

        IRInst lc; lc.op = IROp::LABEL; lc.labelId = condLbl; curFn().emit(lc);
        int cmpR = curFn().newReg();
        IRInst cmp; cmp.op = IROp::LT; cmp.dst = cmpR; cmp.a = idxR; cmp.b = countR;
        curFn().emit(cmp);
        IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = cmpR; jf.labelId = endLbl;
        curFn().emit(jf);

        curCtx().loops.push_back({endLbl, stepLbl});
        pushScope();
        emitBlock(rep->corps);
        popScope();
        curCtx().loops.pop_back();

        IRInst ls; ls.op = IROp::LABEL; ls.labelId = stepLbl; curFn().emit(ls);
        IRInst inc; inc.op = IROp::ADD; inc.dst = idxR; inc.a = idxR; inc.b = oneR;
        curFn().emit(inc);
        IRInst jp; jp.op = IROp::JMP; jp.labelId = condLbl; curFn().emit(jp);
        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(stmt)) {
        int condLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();
        IRInst lc; lc.op = IROp::LABEL; lc.labelId = condLbl; curFn().emit(lc);
        int condR = emitExpr(tq->condition);
        IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = condR; jf.labelId = endLbl;
        curFn().emit(jf);

        curCtx().loops.push_back({endLbl, condLbl});
        pushScope();
        emitBlock(tq->corps);
        popScope();
        curCtx().loops.pop_back();

        IRInst jp; jp.op = IROp::JMP; jp.labelId = condLbl; curFn().emit(jp);
        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(stmt)) {
        int iterExprR = emitExpr(pd->iterable);
        int countR = curFn().newReg();
        int seqR = curFn().newReg();
        IRInst ib; ib.op = IROp::ITER_BEGIN; ib.dst = countR; ib.a = seqR; ib.b = iterExprR;
        curFn().emit(ib);

        int idxR = curFn().newReg();
        IRInst z; z.op = IROp::CONST_INT; z.dst = idxR; z.immI = 0; curFn().emit(z);
        int oneR = curFn().newReg();
        IRInst o; o.op = IROp::CONST_INT; o.dst = oneR; o.immI = 1; curFn().emit(o);

        int condLbl = curFn().newLabel();
        int stepLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();

        IRInst lc; lc.op = IROp::LABEL; lc.labelId = condLbl; curFn().emit(lc);
        int cmpR = curFn().newReg();
        IRInst cmp; cmp.op = IROp::LT; cmp.dst = cmpR; cmp.a = idxR; cmp.b = countR; curFn().emit(cmp);
        IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = cmpR; jf.labelId = endLbl; curFn().emit(jf);

        int itemR = curFn().newReg();
        IRInst ii; ii.op = IROp::ITER_ITEM; ii.dst = itemR; ii.a = seqR; ii.b = idxR; curFn().emit(ii);

        curCtx().loops.push_back({endLbl, stepLbl});
        pushScope();
        if (!pd->destructuration.empty()) {
            for (size_t k = 0; k < pd->destructuration.size(); ++k) {
                int kR = curFn().newReg();
                IRInst ck; ck.op = IROp::CONST_INT; ck.dst = kR; ck.immI = static_cast<int64_t>(k); curFn().emit(ck);
                int vR = curFn().newReg();
                IRInst ig; ig.op = IROp::INDEX_GET; ig.dst = vR; ig.a = itemR; ig.b = kR; curFn().emit(ig);
                curCtx().scopes.back()[pd->destructuration[k]] = {false, false, false, vR};
            }
        } else {
            if (curCtx().capturedLocals.count(pd->variable)) {
                int cellR = curFn().newReg();
                IRInst mc; mc.op = IROp::MAKE_CELL; mc.dst = cellR; mc.a = itemR; curFn().emit(mc);
                curCtx().scopes.back()[pd->variable] = {false, false, true, cellR};
            } else {
                curCtx().scopes.back()[pd->variable] = {false, false, false, itemR};
            }
        }
        emitBlock(pd->corps);
        popScope();
        curCtx().loops.pop_back();

        IRInst ls; ls.op = IROp::LABEL; ls.labelId = stepLbl; curFn().emit(ls);
        IRInst inc; inc.op = IROp::ADD; inc.dst = idxR; inc.a = idxR; inc.b = oneR; curFn().emit(inc);
        IRInst jp; jp.op = IROp::JMP; jp.labelId = condLbl; curFn().emit(jp);
        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(stmt)) {
        int startR = emitExpr(pc->debut);
        int endR = emitExpr(pc->fin);
        int stepR = pc->pas ? emitExpr(pc->pas) : [&]() {
            int r = curFn().newReg();
            IRInst o; o.op = IROp::CONST_INT; o.dst = r; o.immI = 1; curFn().emit(o);
            return r;
        }();
        int varR = curFn().newReg();
        IRInst mv; mv.op = IROp::MOV; mv.dst = varR; mv.a = startR; curFn().emit(mv);
        int zeroR = curFn().newReg();
        IRInst cz; cz.op = IROp::CONST_INT; cz.dst = zeroR; cz.immI = 0; curFn().emit(cz);

        int condLbl = curFn().newLabel();
        int stepLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();
        int negStepLbl = curFn().newLabel();
        int bodyLbl = curFn().newLabel();

        IRInst lc; lc.op = IROp::LABEL; lc.labelId = condLbl; curFn().emit(lc);
        // Handle both positive step (var <= end) and negative step (var >= end)
        int posR = curFn().newReg();
        IRInst cp; cp.op = IROp::GE; cp.dst = posR; cp.a = stepR; cp.b = zeroR; curFn().emit(cp);
        IRInst jn; jn.op = IROp::JMP_IF_FALSE; jn.a = posR; jn.labelId = negStepLbl; curFn().emit(jn);

        int okPos = curFn().newReg();
        IRInst cle; cle.op = IROp::LE; cle.dst = okPos; cle.a = varR; cle.b = endR; curFn().emit(cle);
        IRInst jf1; jf1.op = IROp::JMP_IF_FALSE; jf1.a = okPos; jf1.labelId = endLbl; curFn().emit(jf1);
        IRInst jb; jb.op = IROp::JMP; jb.labelId = bodyLbl; curFn().emit(jb);

        IRInst ln; ln.op = IROp::LABEL; ln.labelId = negStepLbl; curFn().emit(ln);
        int okNeg = curFn().newReg();
        IRInst cge; cge.op = IROp::GE; cge.dst = okNeg; cge.a = varR; cge.b = endR; curFn().emit(cge);
        IRInst jf2; jf2.op = IROp::JMP_IF_FALSE; jf2.a = okNeg; jf2.labelId = endLbl; curFn().emit(jf2);

        IRInst lb; lb.op = IROp::LABEL; lb.labelId = bodyLbl; curFn().emit(lb);
        curCtx().loops.push_back({endLbl, stepLbl});
        pushScope();
        curCtx().scopes.back()[pc->variable] = {false, false, false, varR};
        emitBlock(pc->corps);
        popScope();
        curCtx().loops.pop_back();

        IRInst ls; ls.op = IROp::LABEL; ls.labelId = stepLbl; curFn().emit(ls);
        IRInst inc; inc.op = IROp::ADD; inc.dst = varR; inc.a = varR; inc.b = stepR; curFn().emit(inc);
        IRInst jp; jp.op = IROp::JMP; jp.labelId = condLbl; curFn().emit(jp);
        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (auto sel = std::dynamic_pointer_cast<SelonStmt>(stmt)) {
        int subjR = emitExpr(sel->sujet);
        int endLbl = curFn().newLabel();
        for (const auto& cas : sel->cas) {
            int nextLbl = curFn().newLabel();
            if (!cas.motifsAvances.empty() && cas.motifsAvances.size() == 1 &&
                cas.motifsAvances[0].kind != CasPatternKind::Valeur) {
                const auto& pat = cas.motifsAvances[0];
                pushScope();
                if (pat.kind == CasPatternKind::Joker) {
                    // Always matches
                } else if (pat.kind == CasPatternKind::Variante) {
                    int enR = curFn().newReg();
                    IRInst ce; ce.op = IROp::CONST_STR; ce.dst = enR; ce.strIdx = mod_.internString(pat.enumNom); curFn().emit(ce);
                    int vnR = curFn().newReg();
                    IRInst cv; cv.op = IROp::CONST_STR; cv.dst = vnR; cv.strIdx = mod_.internString(pat.varianteNom); curFn().emit(cv);
                    int arR = curFn().newReg();
                    IRInst ca; ca.op = IROp::CONST_INT; ca.dst = arR;
                    ca.immI = pat.aParentheses ? static_cast<int64_t>(pat.bindings.size()) : -1;
                    curFn().emit(ca);
                    int okR = curFn().newReg();
                    IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = okR; cb.strIdx = mod_.internString("__motif_variante");
                    cb.regs = {subjR, enR, vnR, arR};
                    curFn().emit(cb);
                    IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = okR; jf.labelId = nextLbl; curFn().emit(jf);

                    for (size_t bi = 0; bi < pat.bindings.size(); ++bi) {
                        if (pat.bindings[bi] == "_") continue;
                        int idxR = curFn().newReg();
                        IRInst ci; ci.op = IROp::CONST_INT; ci.dst = idxR; ci.immI = static_cast<int64_t>(bi); curFn().emit(ci);
                        int valR = curFn().newReg();
                        IRInst cf; cf.op = IROp::CALL_BUILTIN; cf.dst = valR; cf.strIdx = mod_.internString("__motif_champ");
                        cf.regs = {subjR, idxR};
                        curFn().emit(cf);
                        curCtx().scopes.back()[pat.bindings[bi]] = {false, false, false, valR};
                        curFn().regNames[valR] = pat.bindings[bi];
                    }
                } else if (pat.kind == CasPatternKind::Tuple) {
                    int arR = curFn().newReg();
                    IRInst ca; ca.op = IROp::CONST_INT; ca.dst = arR; ca.immI = static_cast<int64_t>(pat.bindings.size()); curFn().emit(ca);
                    int okR = curFn().newReg();
                    IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = okR; cb.strIdx = mod_.internString("__motif_tuple");
                    cb.regs = {subjR, arR};
                    curFn().emit(cb);
                    IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = okR; jf.labelId = nextLbl; curFn().emit(jf);

                    for (size_t bi = 0; bi < pat.bindings.size(); ++bi) {
                        if (pat.bindings[bi] == "_") continue;
                        int idxR = curFn().newReg();
                        IRInst ci; ci.op = IROp::CONST_INT; ci.dst = idxR; ci.immI = static_cast<int64_t>(bi); curFn().emit(ci);
                        int valR = curFn().newReg();
                        IRInst ig; ig.op = IROp::INDEX_GET; ig.dst = valR; ig.a = subjR; ig.b = idxR; curFn().emit(ig);
                        curCtx().scopes.back()[pat.bindings[bi]] = {false, false, false, valR};
                        curFn().regNames[valR] = pat.bindings[bi];
                    }
                }
                if (cas.garde) {
                    int gR = emitExpr(cas.garde);
                    IRInst jg; jg.op = IROp::JMP_IF_FALSE; jg.a = gR; jg.labelId = nextLbl; curFn().emit(jg);
                }
                emitBlock(cas.corps);
                popScope();
                IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);
                IRInst ln; ln.op = IROp::LABEL; ln.labelId = nextLbl; curFn().emit(ln);
                continue;
            }

            // Classic value or multi-value case (`cas 1, 2, 3 [si garde]`)
            int bodyLbl = curFn().newLabel();
            for (const auto& m : cas.motifs) {
                int mR = emitExpr(m);
                int eqR = curFn().newReg();
                IRInst eq; eq.op = IROp::EQ; eq.dst = eqR; eq.a = subjR; eq.b = mR; curFn().emit(eq);
                IRInst jt; jt.op = IROp::JMP_IF_TRUE; jt.a = eqR; jt.labelId = bodyLbl; curFn().emit(jt);
            }
            IRInst jn; jn.op = IROp::JMP; jn.labelId = nextLbl; curFn().emit(jn);
            IRInst lb; lb.op = IROp::LABEL; lb.labelId = bodyLbl; curFn().emit(lb);
            pushScope();
            if (cas.garde) {
                int gR = emitExpr(cas.garde);
                IRInst jg; jg.op = IROp::JMP_IF_FALSE; jg.a = gR; jg.labelId = nextLbl; curFn().emit(jg);
            }
            emitBlock(cas.corps);
            popScope();
            IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);
            IRInst ln; ln.op = IROp::LABEL; ln.labelId = nextLbl; curFn().emit(ln);
        }
        if (!sel->defautCorps.empty()) {
            pushScope();
            emitBlock(sel->defautCorps);
            popScope();
        }
        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (auto tst = std::dynamic_pointer_cast<TesterStmt>(stmt)) {
        std::vector<int> caps;
        std::string internalName = "test_" + std::to_string(mod_.tests.size()) + "_" + std::to_string(lambdaCounter_++);
        int fidx = compileFunctionBody(internalName, "test:" + tst->nom, curCtx().fichier, tst->loc.ligne,
                                       {}, tst->corps, nullptr, false, "", caps, false);
        IRTestCase tc;
        tc.nom = tst->nom;
        tc.fichier = curCtx().fichier;
        tc.ligne = tst->loc.ligne;
        tc.funcIdx = fidx;
        mod_.tests.push_back(std::move(tc));
        return;
    }

    if (auto ver = std::dynamic_pointer_cast<VerifierStmt>(stmt)) {
        int condR = emitExpr(ver->condition);
        int msgR = ver->message ? emitExpr(ver->message) : [&]() {
            int r = curFn().newReg();
            IRInst cs; cs.op = IROp::CONST_STR; cs.dst = r;
            cs.strIdx = mod_.internString("Vérification échouée à la ligne " + std::to_string(ver->loc.ligne));
            curFn().emit(cs);
            return r;
        }();
        int dstR = curFn().newReg();
        IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = dstR; cb.strIdx = mod_.internString("affirmer");
        cb.regs = {condR, msgR};
        curFn().emit(cb);
        return;
    }

    if (auto av = std::dynamic_pointer_cast<AvecStmt>(stmt)) {
        int resR = emitExpr(av->ressource);
        int excLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();

        IRInst te; te.op = IROp::TRY_ENTER; te.labelId = excLbl; curFn().emit(te);
        pushScope();
        curCtx().scopes.back()[av->variable] = {false, false, false, resR};
        curFn().regNames[resR] = av->variable;
        emitBlock(av->corps);
        popScope();
        IRInst tl; tl.op = IROp::TRY_LEAVE; curFn().emit(tl);

        // Normal deterministic cleanup
        int ig1 = curFn().newReg();
        IRInst cl1; cl1.op = IROp::CALL_BUILTIN; cl1.dst = ig1; cl1.strIdx = mod_.internString("__fermer_ressource");
        cl1.regs = {resR};
        curFn().emit(cl1);
        IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);

        // Exception deterministic cleanup + rethrow
        IRInst lx; lx.op = IROp::LABEL; lx.labelId = excLbl; curFn().emit(lx);
        int savedExc = curFn().newReg();
        IRInst ge; ge.op = IROp::GET_EXC; ge.dst = savedExc; curFn().emit(ge);
        IRInst cx; cx.op = IROp::CLEAR_EXC; curFn().emit(cx);
        int ig2 = curFn().newReg();
        IRInst cl2; cl2.op = IROp::CALL_BUILTIN; cl2.dst = ig2; cl2.strIdx = mod_.internString("__fermer_ressource");
        cl2.regs = {resR};
        curFn().emit(cl2);
        IRInst rs; rs.op = IROp::RESTORE_EXC; rs.a = savedExc; curFn().emit(rs);
        IRInst th; th.op = IROp::THROW; th.a = savedExc; curFn().emit(th);

        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (std::dynamic_pointer_cast<MacroDeclStmt>(stmt)) {
        return;
    }

    if (std::dynamic_pointer_cast<ArreterStmt>(stmt)) {
        if (!curCtx().loops.empty()) {
            IRInst j; j.op = IROp::JMP; j.labelId = curCtx().loops.back().breakLabel;
            curFn().emit(j);
        }
        return;
    }

    if (std::dynamic_pointer_cast<ContinuerStmt>(stmt)) {
        if (!curCtx().loops.empty()) {
            IRInst j; j.op = IROp::JMP; j.labelId = curCtx().loops.back().continueLabel;
            curFn().emit(j);
        }
        return;
    }

    if (auto ret = std::dynamic_pointer_cast<RetournerStmt>(stmt)) {
        int r = ret->valeur ? emitExpr(ret->valeur) : [&]() {
            int x = curFn().newReg(); IRInst c; c.op = IROp::CONST_NUL; c.dst = x; curFn().emit(c); return x;
        }();
        IRInst ri; ri.op = IROp::RET; ri.a = r;
        curFn().emit(ri);
        return;
    }

    if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(stmt)) {
        // Nested function inside a block/function — boxed in HxCell so self-recursion works cleanly!
        int nulR = curFn().newReg();
        IRInst cn; cn.op = IROp::CONST_NUL; cn.dst = nulR;
        curFn().emit(cn);
        int cellReg = curFn().newReg();
        IRInst mcell; mcell.op = IROp::MAKE_CELL; mcell.dst = cellReg; mcell.a = nulR;
        curFn().emit(mcell);
        curCtx().scopes.back()[fn->nom] = {false, false, true, cellReg};

        std::vector<int> caps;
        std::string iname = "nested_" + fn->nom + "_" + std::to_string(lambdaCounter_++);
        int fidx = compileFunctionBody(iname, fn->nom, curCtx().fichier, fn->loc.ligne,
                                       fn->params, fn->corps, nullptr, false, curCtx().classeCourante, caps, fn->estAsynchrone);
        int fnReg = curFn().newReg();
        IRInst mc;
        mc.op = IROp::MAKE_CLOSURE;
        mc.dst = fnReg;
        mc.funcIdx = fidx;
        mc.strIdx = mod_.internString(fn->nom);
        mc.immI = static_cast<int64_t>(fn->params.size());
        mc.regs = std::move(caps);
        curFn().emit(mc);

        IRInst cs; cs.op = IROp::CELL_SET; cs.a = cellReg; cs.b = fnReg;
        curFn().emit(cs);
        return;
    }

    if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(stmt)) {
        IRInst rc;
        rc.op = IROp::REG_CLASS;
        rc.strIdx = mod_.internString(cl->nom);
        rc.strIdx2 = mod_.internString(cl->parent);
        rc.immI = 0;
        curFn().emit(rc);

        for (const auto& ch : cl->champs) {
            int defR = ch.defaut ? emitExpr(ch.defaut) : [&]() {
                int x = curFn().newReg(); IRInst c; c.op = IROp::CONST_NUL; c.dst = x; curFn().emit(c); return x;
            }();
            IRInst rf;
            rf.op = IROp::REG_FIELD;
            rf.strIdx = mod_.internString(cl->nom);
            rf.strIdx2 = mod_.internString(ch.nom);
            rf.a = defR;
            curFn().emit(rf);
        }

        auto regMethod = [&](const std::shared_ptr<FonctionStmt>& m) {
            std::vector<int> caps;
            int fidx = compileFunctionBody("cls_" + cl->nom + "_" + m->nom + "_" + std::to_string(lambdaCounter_++),
                                           cl->nom + "." + m->nom, curCtx().fichier, m->loc.ligne,
                                           m->params, m->corps, nullptr, true, cl->nom, caps, m->estAsynchrone);
            int fnR = curFn().newReg();
            IRInst mc;
            mc.op = IROp::MAKE_CLOSURE;
            mc.dst = fnR;
            mc.funcIdx = fidx;
            mc.strIdx = mod_.internString(cl->nom + "." + m->nom);
            mc.immI = static_cast<int64_t>(m->params.size() + 1);
            mc.regs = std::move(caps);
            curFn().emit(mc);

            IRInst rm;
            rm.op = IROp::REG_METHOD;
            rm.strIdx = mod_.internString(cl->nom);
            rm.strIdx2 = mod_.internString(m->nom);
            rm.a = fnR;
            curFn().emit(rm);
        };
        if (cl->constructeur) regMethod(cl->constructeur);
        for (const auto& m : cl->methodes) regMethod(m);

        // Bind class constructor closure in scope so classes can be imported & passed to est_instance!
        classNames_.insert(cl->nom);
        int ctorFnIdx = static_cast<int>(mod_.functions.size());
        {
            IRFunc cf;
            cf.nom = "ctor_" + cl->nom + "_" + std::to_string(lambdaCounter_++);
            cf.nomAffiche = cl->nom;
            cf.fichier = curCtx().fichier;
            int argN = cl->constructeur ? static_cast<int>(cl->constructeur->params.size()) : 0;
            std::vector<int> aregs;
            for (int k = 0; k < argN; ++k) {
                int pr = cf.newReg();
                IRInst la; la.op = IROp::LOAD_ARG; la.dst = pr; la.immI = k; cf.emit(la);
                aregs.push_back(pr);
            }
            int resR = cf.newReg();
            IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = resR; cb.strIdx = mod_.internString(cl->nom);
            cb.regs = std::move(aregs); cf.emit(cb);
            IRInst ret; ret.op = IROp::RET; ret.a = resR; cf.emit(ret);
            mod_.functions.push_back(std::move(cf));
        }
        int cnR = curFn().newReg();
        IRInst mc; mc.op = IROp::MAKE_CLOSURE; mc.dst = cnR; mc.funcIdx = ctorFnIdx;
        mc.strIdx = mod_.internString(cl->nom);
        mc.immI = cl->constructeur ? static_cast<int64_t>(cl->constructeur->params.size()) : 0;
        curFn().emit(mc);
        if (resolveVar(cl->nom)) emitStoreVar(cl->nom, cnR);
        return;
    }

    if (auto st = std::dynamic_pointer_cast<StructureStmt>(stmt)) {
        IRInst rc;
        rc.op = IROp::REG_CLASS;
        rc.strIdx = mod_.internString(st->nom);
        rc.strIdx2 = mod_.internString("");
        rc.immI = 1;
        curFn().emit(rc);

        std::vector<std::string> forder;
        for (const auto& ch : st->champs) {
            forder.push_back(ch.nom);
            int defR = ch.defaut ? emitExpr(ch.defaut) : [&]() {
                int x = curFn().newReg(); IRInst c; c.op = IROp::CONST_NUL; c.dst = x; curFn().emit(c); return x;
            }();
            IRInst rf;
            rf.op = IROp::REG_FIELD;
            rf.strIdx = mod_.internString(st->nom);
            rf.strIdx2 = mod_.internString(ch.nom);
            rf.a = defR;
            curFn().emit(rf);
        }
        structFieldOrder_[st->nom] = forder;

        for (const auto& m : st->methodes) {
            std::vector<int> caps;
            int fidx = compileFunctionBody("str_" + st->nom + "_" + m->nom + "_" + std::to_string(lambdaCounter_++),
                                           st->nom + "." + m->nom, curCtx().fichier, m->loc.ligne,
                                           m->params, m->corps, nullptr, true, st->nom, caps, m->estAsynchrone);
            int fnR = curFn().newReg();
            IRInst mc; mc.op = IROp::MAKE_CLOSURE; mc.dst = fnR; mc.funcIdx = fidx;
            mc.strIdx = mod_.internString(st->nom + "." + m->nom);
            mc.immI = static_cast<int64_t>(m->params.size() + 1);
            mc.regs = std::move(caps);
            curFn().emit(mc);
            IRInst rm; rm.op = IROp::REG_METHOD; rm.strIdx = mod_.internString(st->nom);
            rm.strIdx2 = mod_.internString(m->nom); rm.a = fnR;
            curFn().emit(rm);
        }
        classNames_.insert(st->nom);
        int ctorFnIdx = static_cast<int>(mod_.functions.size());
        {
            IRFunc cf;
            cf.nom = "ctor_" + st->nom + "_" + std::to_string(lambdaCounter_++);
            cf.nomAffiche = st->nom;
            cf.fichier = curCtx().fichier;
            std::vector<int> aregs;
            for (size_t k = 0; k < st->champs.size(); ++k) {
                int pr = cf.newReg();
                IRInst la; la.op = IROp::LOAD_ARG; la.dst = pr; la.immI = static_cast<int64_t>(k); cf.emit(la);
                aregs.push_back(pr);
            }
            int resR = cf.newReg();
            IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = resR; cb.strIdx = mod_.internString(st->nom);
            cb.regs = std::move(aregs); cf.emit(cb);
            IRInst ret; ret.op = IROp::RET; ret.a = resR; cf.emit(ret);
            mod_.functions.push_back(std::move(cf));
        }
        int snR = curFn().newReg();
        IRInst mc; mc.op = IROp::MAKE_CLOSURE; mc.dst = snR; mc.funcIdx = ctorFnIdx;
        mc.strIdx = mod_.internString(st->nom);
        mc.immI = static_cast<int64_t>(st->champs.size());
        curFn().emit(mc);
        if (resolveVar(st->nom)) emitStoreVar(st->nom, snR);
        return;
    }

    if (auto en = std::dynamic_pointer_cast<EnumerationStmt>(stmt)) {
        std::string nsClass = "__enum_" + en->nom;
        IRInst rc; rc.op = IROp::REG_CLASS; rc.strIdx = mod_.internString(nsClass); rc.strIdx2 = mod_.internString(""); rc.immI = 0;
        curFn().emit(rc);

        int nsObj = curFn().newReg();
        IRInst mk; mk.op = IROp::CALL_BUILTIN; mk.dst = nsObj; mk.strIdx = mod_.internString(nsClass);
        curFn().emit(mk);

        for (const auto& v : en->variantes) {
            enumVariants_[en->nom].insert(v.nom);
            if (v.champs.empty()) {
                int evR = curFn().newReg();
                IRInst me; me.op = IROp::MAKE_ENUM; me.dst = evR;
                me.strIdx = mod_.internString(en->nom);
                me.strIdx2 = mod_.internString(v.nom);
                curFn().emit(me);
                IRInst as; as.op = IROp::ATTR_SET; as.a = nsObj; as.strIdx = mod_.internString(v.nom); as.b = evR;
                curFn().emit(as);
            } else {
                // Generate variant constructor function
                int fidx = static_cast<int>(mod_.functions.size());
                IRFunc vf;
                vf.nom = "enum_" + en->nom + "_" + v.nom + "_" + std::to_string(lambdaCounter_++);
                vf.nomAffiche = en->nom + "." + v.nom;
                vf.fichier = curCtx().fichier;
                std::vector<int> payloadRegs;
                for (size_t i = 0; i < v.champs.size(); ++i) {
                    int pr = vf.newReg();
                    IRInst la; la.op = IROp::LOAD_ARG; la.dst = pr; la.immI = static_cast<int64_t>(i);
                    vf.emit(la);
                    payloadRegs.push_back(pr);
                }
                int resR = vf.newReg();
                IRInst me; me.op = IROp::MAKE_ENUM; me.dst = resR;
                me.strIdx = mod_.internString(en->nom);
                me.strIdx2 = mod_.internString(v.nom);
                me.regs = std::move(payloadRegs);
                vf.emit(me);
                IRInst ret; ret.op = IROp::RET; ret.a = resR; vf.emit(ret);
                mod_.functions.push_back(std::move(vf));

                int clR = curFn().newReg();
                IRInst mc; mc.op = IROp::MAKE_CLOSURE; mc.dst = clR; mc.funcIdx = fidx;
                mc.strIdx = mod_.internString(en->nom + "." + v.nom);
                mc.immI = static_cast<int64_t>(v.champs.size());
                curFn().emit(mc);
                IRInst as; as.op = IROp::ATTR_SET; as.a = nsObj; as.strIdx = mod_.internString(v.nom); as.b = clR;
                curFn().emit(as);
            }
        }
        if (resolveVar(en->nom)) emitStoreVar(en->nom, nsObj);
        else curCtx().scopes.back()[en->nom] = {false, false, false, nsObj};
        return;
    }

    if (auto ess = std::dynamic_pointer_cast<EssayerStmt>(stmt)) {
        bool hasFinally = !ess->enfinCorps.empty();
        int catchEntryLbl = curFn().newLabel();
        int finallyNormalLbl = curFn().newLabel();
        int finallyExcLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();

        // Try body
        IRInst te; te.op = IROp::TRY_ENTER; te.labelId = catchEntryLbl; curFn().emit(te);
        pushScope();
        emitBlock(ess->corps);
        popScope();
        IRInst tl; tl.op = IROp::TRY_LEAVE; curFn().emit(tl);
        IRInst jn; jn.op = IROp::JMP; jn.labelId = hasFinally ? finallyNormalLbl : endLbl; curFn().emit(jn);

        // Catch clauses
        IRInst lce; lce.op = IROp::LABEL; lce.labelId = catchEntryLbl; curFn().emit(lce);
        for (const auto& cl : ess->attrapers) {
            int nextCatchLbl = curFn().newLabel();
            int okR = curFn().newReg();
            int errR = curFn().newReg();
            IRInst cc;
            cc.op = IROp::CATCH_CHECK;
            cc.dst = okR;
            cc.a = errR;
            cc.strIdx = mod_.internString(cl.typeErreur);
            curFn().emit(cc);

            IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = okR; jf.labelId = nextCatchLbl; curFn().emit(jf);

            if (hasFinally) {
                IRInst te2; te2.op = IROp::TRY_ENTER; te2.labelId = finallyExcLbl; curFn().emit(te2);
            }
            pushScope();
            if (!cl.variable.empty()) {
                curCtx().scopes.back()[cl.variable] = {false, false, false, errR};
            }
            emitBlock(cl.corps);
            popScope();
            if (hasFinally) {
                IRInst tl2; tl2.op = IROp::TRY_LEAVE; curFn().emit(tl2);
            }
            IRInst jd; jd.op = IROp::JMP; jd.labelId = hasFinally ? finallyNormalLbl : endLbl; curFn().emit(jd);

            IRInst lnc; lnc.op = IROp::LABEL; lnc.labelId = nextCatchLbl; curFn().emit(lnc);
        }

        // Unmatched exception
        if (hasFinally) {
            IRInst lfe; lfe.op = IROp::LABEL; lfe.labelId = finallyExcLbl; curFn().emit(lfe);
            int savedExc = curFn().newReg();
            IRInst ge; ge.op = IROp::GET_EXC; ge.dst = savedExc; curFn().emit(ge);
            IRInst clx; clx.op = IROp::CLEAR_EXC; curFn().emit(clx);
            pushScope();
            emitBlock(ess->enfinCorps);
            popScope();
            IRInst rs; rs.op = IROp::RESTORE_EXC; rs.a = savedExc; curFn().emit(rs);
            // Re-propagate exception using THROW
            IRInst th; th.op = IROp::THROW; th.a = savedExc; curFn().emit(th);

            IRInst lfn; lfn.op = IROp::LABEL; lfn.labelId = finallyNormalLbl; curFn().emit(lfn);
            pushScope();
            emitBlock(ess->enfinCorps);
            popScope();
        } else {
            // Re-throw unmatched exception to outer handler
            int savedExc = curFn().newReg();
            IRInst ge; ge.op = IROp::GET_EXC; ge.dst = savedExc; curFn().emit(ge);
            IRInst th; th.op = IROp::THROW; th.a = savedExc; curFn().emit(th);
        }

        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return;
    }

    if (auto lev = std::dynamic_pointer_cast<LeverStmt>(stmt)) {
        int r = emitExpr(lev->expression);
        IRInst th; th.op = IROp::THROW; th.a = r;
        curFn().emit(th);
        return;
    }

    if (auto imp = std::dynamic_pointer_cast<ImporterStmt>(stmt)) {
        int modR = curFn().newReg();
        if (ModuleResolver::estModuleStandard(imp->module)) {
            IRInst ls; ls.op = IROp::LOAD_STDLIB; ls.dst = modR; ls.strIdx = mod_.internString(imp->module);
            curFn().emit(ls);
        } else {
            int gidx = allocGlobal("__module_obj::" + imp->module);
            IRInst lg; lg.op = IROp::LOAD_GLOBAL; lg.dst = modR; lg.immI = gidx;
            curFn().emit(lg);
        }

        bool isTopLevel = (ctxStack_.size() == 1 && curCtx().scopes.size() == 1);
        auto bindSym = [&](const std::string& name, int reg) {
            if (isTopLevel) {
                int gidx = allocGlobal(name);
                IRInst sg; sg.op = IROp::STORE_GLOBAL; sg.immI = gidx; sg.a = reg;
                curFn().emit(sg);
                curCtx().scopes.front()[name] = {true, false, false, gidx};
            } else {
                curCtx().scopes.back()[name] = {false, false, false, reg};
            }
        };

        if (!imp->estDepuis) {
            std::string bindName = imp->alias.empty() ? imp->module : imp->alias;
            size_t dot = bindName.rfind('.');
            if (imp->alias.empty() && dot != std::string::npos) bindName = bindName.substr(dot + 1);
            // Séparer l'espace de noms des modules partageant le nom d'une conversion native (ex. texte / texte(...))
            if (estConversionNative(bindName)) {
                bindSym("__hx_modns::" + bindName, modR);
            } else {
                bindSym(bindName, modR);
            }
        } else {
            for (const auto& sym : imp->symboles) {
                std::string localName = sym.alias.empty() ? sym.nom : sym.alias;
                int valR = curFn().newReg();
                IRInst ag; ag.op = IROp::ATTR_GET; ag.dst = valR; ag.a = modR; ag.strIdx = mod_.internString(sym.nom);
                curFn().emit(ag);
                bindSym(localName, valR);
            }
        }
        return;
    }
}

// ============================================================================
// Expression Lowering
// ============================================================================

bool IRBuilder::estConversionNative(const std::string& name) {
    return name == "texte" || name == "entier" || name == "decimal" || name == "nombre" ||
           name == "booleen" || name == "liste" || name == "tuple" || name == "ensemble";
}

int IRBuilder::emitMemberTarget(const ExprPtr& objExpr) {
    if (auto oid = std::dynamic_pointer_cast<IdentExpr>(objExpr)) {
        if (estConversionNative(oid->nom) && !resolveVar(oid->nom)) {
            std::string nsKey = "__hx_modns::" + oid->nom;
            if (resolveVar(nsKey)) {
                return emitLoadVar(nsKey);
            }
        }
    }
    return emitExpr(objExpr);
}

std::vector<int> IRBuilder::emitCallArgsWithKwargs(const std::vector<AppelArg>& args) {
    std::vector<int> posRegs;
    std::vector<int> kwPairRegs;
    for (const auto& a : args) {
        if (a.nom.empty()) {
            posRegs.push_back(emitExpr(a.valeur));
        } else {
            int kR = curFn().newReg();
            IRInst ks; ks.op = IROp::CONST_STR; ks.dst = kR; ks.strIdx = mod_.internString(a.nom);
            curFn().emit(ks);
            int vR = emitExpr(a.valeur);
            kwPairRegs.push_back(kR);
            kwPairRegs.push_back(vR);
        }
    }
    if (!kwPairRegs.empty()) {
        int kwR = curFn().newReg();
        IRInst mk; mk.op = IROp::MAKE_KWARGS; mk.dst = kwR; mk.regs = std::move(kwPairRegs);
        curFn().emit(mk);
        posRegs.push_back(kwR);
    }
    return posRegs;
}

int IRBuilder::emitExpr(const ExprPtr& expr) {
    if (!expr) {
        int r = curFn().newReg();
        IRInst c; c.op = IROp::CONST_NUL; c.dst = r; curFn().emit(c);
        return r;
    }

    if (auto li = std::dynamic_pointer_cast<LitEntierExpr>(expr)) {
        int r = curFn().newReg();
        IRInst c; c.op = IROp::CONST_INT; c.dst = r; c.immI = li->valeur; curFn().emit(c);
        return r;
    }
    if (auto ld = std::dynamic_pointer_cast<LitDecimalExpr>(expr)) {
        int r = curFn().newReg();
        IRInst c; c.op = IROp::CONST_FLOAT; c.dst = r; c.immF = ld->valeur; curFn().emit(c);
        return r;
    }
    if (auto ls = std::dynamic_pointer_cast<LitTexteExpr>(expr)) {
        int r = curFn().newReg();
        IRInst c; c.op = IROp::CONST_STR; c.dst = r; c.strIdx = mod_.internString(ls->valeur); curFn().emit(c);
        return r;
    }
    if (auto lb = std::dynamic_pointer_cast<LitBoolExpr>(expr)) {
        int r = curFn().newReg();
        IRInst c; c.op = IROp::CONST_BOOL; c.dst = r; c.immI = lb->valeur ? 1 : 0; curFn().emit(c);
        return r;
    }
    if (std::dynamic_pointer_cast<LitNulExpr>(expr)) {
        int r = curFn().newReg();
        IRInst c; c.op = IROp::CONST_NUL; c.dst = r; curFn().emit(c);
        return r;
    }
    if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(expr)) {
        std::vector<int> regs;
        for (const auto& p : ft->parties) regs.push_back(emitExpr(p));
        int r = curFn().newReg();
        IRInst fs; fs.op = IROp::FORMAT_STR; fs.dst = r; fs.regs = std::move(regs);
        curFn().emit(fs);
        return r;
    }
    if (auto id = std::dynamic_pointer_cast<IdentExpr>(expr)) {
        if (!resolveVar(id->nom)) {
            if (id->nom == "Aucun") {
                int r = curFn().newReg();
                IRInst me; me.op = IROp::MAKE_ENUM; me.dst = r;
                me.strIdx = mod_.internString("Option");
                me.strIdx2 = mod_.internString("Aucun");
                curFn().emit(me);
                return r;
            }
            if (id->nom == "Resultat" || id->nom == "Option") {
                int r = curFn().newReg();
                IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = r;
                cb.strIdx = mod_.internString("__ns_" + id->nom);
                curFn().emit(cb);
                return r;
            }
        }
        return emitLoadVar(id->nom);
    }
    if (auto lst = std::dynamic_pointer_cast<ListeExpr>(expr)) {
        std::vector<int> regs;
        for (const auto& el : lst->elements) regs.push_back(emitExpr(el));
        int r = curFn().newReg();
        IRInst ml; ml.op = IROp::MAKE_LIST; ml.dst = r; ml.regs = std::move(regs); curFn().emit(ml);
        return r;
    }
    if (auto dic = std::dynamic_pointer_cast<DicoExpr>(expr)) {
        std::vector<int> regs;
        for (const auto& kv : dic->paires) {
            regs.push_back(emitExpr(kv.first));
            regs.push_back(emitExpr(kv.second));
        }
        int r = curFn().newReg();
        IRInst md; md.op = IROp::MAKE_DICT; md.dst = r; md.regs = std::move(regs); curFn().emit(md);
        return r;
    }
    if (auto tup = std::dynamic_pointer_cast<TupleExpr>(expr)) {
        std::vector<int> regs;
        for (const auto& el : tup->elements) regs.push_back(emitExpr(el));
        int r = curFn().newReg();
        IRInst mt; mt.op = IROp::MAKE_TUPLE; mt.dst = r; mt.regs = std::move(regs); curFn().emit(mt);
        return r;
    }
    if (auto ens = std::dynamic_pointer_cast<EnsembleExpr>(expr)) {
        std::vector<int> regs;
        for (const auto& el : ens->elements) regs.push_back(emitExpr(el));
        int r = curFn().newReg();
        IRInst ms; ms.op = IROp::MAKE_SET; ms.dst = r; ms.regs = std::move(regs); curFn().emit(ms);
        return r;
    }
    if (auto una = std::dynamic_pointer_cast<UnaExpr>(expr)) {
        int opR = emitExpr(una->operande);
        if (una->op == UnaryOp::Plus) return opR;
        int r = curFn().newReg();
        IRInst ins; ins.op = (una->op == UnaryOp::Non) ? IROp::NOT : IROp::NEG;
        ins.dst = r; ins.a = opR; curFn().emit(ins);
        return r;
    }
    if (auto bin = std::dynamic_pointer_cast<BinExpr>(expr)) {
        // Short-circuit logic: et, ou, ??
        if (bin->op == BinaryOp::Et) {
            int resR = curFn().newReg();
            int lR = emitExpr(bin->gauche);
            int falseLbl = curFn().newLabel();
            int endLbl = curFn().newLabel();
            IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = lR; jf.labelId = falseLbl; curFn().emit(jf);
            int rR = emitExpr(bin->droite);
            int rNot = curFn().newReg();
            IRInst n1; n1.op = IROp::NOT; n1.dst = rNot; n1.a = rR; curFn().emit(n1);
            IRInst n2; n2.op = IROp::NOT; n2.dst = resR; n2.a = rNot; curFn().emit(n2);
            IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);
            IRInst lf; lf.op = IROp::LABEL; lf.labelId = falseLbl; curFn().emit(lf);
            IRInst cf; cf.op = IROp::CONST_BOOL; cf.dst = resR; cf.immI = 0; curFn().emit(cf);
            IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
            return resR;
        }
        if (bin->op == BinaryOp::Ou) {
            int resR = curFn().newReg();
            int lR = emitExpr(bin->gauche);
            int trueLbl = curFn().newLabel();
            int endLbl = curFn().newLabel();
            IRInst jt; jt.op = IROp::JMP_IF_TRUE; jt.a = lR; jt.labelId = trueLbl; curFn().emit(jt);
            int rR = emitExpr(bin->droite);
            int rNot = curFn().newReg();
            IRInst n1; n1.op = IROp::NOT; n1.dst = rNot; n1.a = rR; curFn().emit(n1);
            IRInst n2; n2.op = IROp::NOT; n2.dst = resR; n2.a = rNot; curFn().emit(n2);
            IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);
            IRInst lt; lt.op = IROp::LABEL; lt.labelId = trueLbl; curFn().emit(lt);
            IRInst ct; ct.op = IROp::CONST_BOOL; ct.dst = resR; ct.immI = 1; curFn().emit(ct);
            IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
            return resR;
        }
        if (bin->op == BinaryOp::Coalesce) {
            int resR = curFn().newReg();
            int lR = emitExpr(bin->gauche);
            int nulR = curFn().newReg();
            IRInst cn; cn.op = IROp::CONST_NUL; cn.dst = nulR; curFn().emit(cn);
            int isNul = curFn().newReg();
            IRInst eq; eq.op = IROp::EQ; eq.dst = isNul; eq.a = lR; eq.b = nulR; curFn().emit(eq);
            int fallbackLbl = curFn().newLabel();
            int endLbl = curFn().newLabel();
            IRInst jt; jt.op = IROp::JMP_IF_TRUE; jt.a = isNul; jt.labelId = fallbackLbl; curFn().emit(jt);
            IRInst m1; m1.op = IROp::MOV; m1.dst = resR; m1.a = lR; curFn().emit(m1);
            IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);
            IRInst lf; lf.op = IROp::LABEL; lf.labelId = fallbackLbl; curFn().emit(lf);
            int rR = emitExpr(bin->droite);
            IRInst m2; m2.op = IROp::MOV; m2.dst = resR; m2.a = rR; curFn().emit(m2);
            IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
            return resR;
        }

        int lR = emitExpr(bin->gauche);
        int rR = emitExpr(bin->droite);
        int dst = curFn().newReg();
        IRInst ins;
        ins.dst = dst; ins.a = lR; ins.b = rR;
        switch (bin->op) {
            case BinaryOp::Add: ins.op = IROp::ADD; break;
            case BinaryOp::Sub: ins.op = IROp::SUB; break;
            case BinaryOp::Mul: ins.op = IROp::MUL; break;
            case BinaryOp::Div: ins.op = IROp::DIV; break;
            case BinaryOp::FloorDiv: ins.op = IROp::FLOORDIV; break;
            case BinaryOp::Mod: ins.op = IROp::MOD; break;
            case BinaryOp::Pow: ins.op = IROp::POW; break;
            case BinaryOp::Eq: ins.op = IROp::EQ; break;
            case BinaryOp::Neq: ins.op = IROp::NEQ; break;
            case BinaryOp::Lt: ins.op = IROp::LT; break;
            case BinaryOp::Le: ins.op = IROp::LE; break;
            case BinaryOp::Gt: ins.op = IROp::GT; break;
            case BinaryOp::Ge: ins.op = IROp::GE; break;
            case BinaryOp::Dans: ins.op = IROp::OP_IN; break;
            case BinaryOp::PasDans: {
                int tmp = curFn().newReg();
                IRInst inOp; inOp.op = IROp::OP_IN; inOp.dst = tmp; inOp.a = lR; inOp.b = rR; curFn().emit(inOp);
                IRInst nt; nt.op = IROp::NOT; nt.dst = dst; nt.a = tmp; curFn().emit(nt);
                return dst;
            }
            default: ins.op = IROp::ADD; break;
        }
        curFn().emit(ins);
        return dst;
    }
    if (auto ix = std::dynamic_pointer_cast<IndexExpr>(expr)) {
        int tR = emitExpr(ix->cible);
        int iR = emitExpr(ix->indice);
        int r = curFn().newReg();
        IRInst ig; ig.op = IROp::INDEX_GET; ig.dst = r; ig.a = tR; ig.b = iR; curFn().emit(ig);
        return r;
    }
    if (auto sl = std::dynamic_pointer_cast<SliceExpr>(expr)) {
        int tR = emitExpr(sl->cible);
        auto optE = [&](const ExprPtr& e) {
            if (e) return emitExpr(e);
            int n = curFn().newReg(); IRInst c; c.op = IROp::CONST_NUL; c.dst = n; curFn().emit(c); return n;
        };
        int dR = optE(sl->debut);
        int fR = optE(sl->fin);
        int pR = optE(sl->pas);
        int r = curFn().newReg();
        IRInst sg; sg.op = IROp::SLICE_GET; sg.dst = r; sg.regs = {tR, dR, fR, pR}; curFn().emit(sg);
        return r;
    }
    if (auto mem = std::dynamic_pointer_cast<MembreExpr>(expr)) {
        int oR = emitMemberTarget(mem->objet);
        int r = curFn().newReg();
        IRInst ag; ag.op = IROp::ATTR_GET; ag.dst = r; ag.a = oR; ag.strIdx = mod_.internString(mem->membre);
        curFn().emit(ag);
        return r;
    }
    if (auto app = std::dynamic_pointer_cast<AppelExpr>(expr)) {
        // Method call: obj.methode(args...) — supports named arguments via trailing HX_KWARGS!
        if (auto mem = std::dynamic_pointer_cast<MembreExpr>(app->cible)) {
            int oR = emitMemberTarget(mem->objet);
            std::vector<int> argRegs = emitCallArgsWithKwargs(app->args);
            int r = curFn().newReg();
            IRInst cm; cm.op = IROp::CALL_METHOD; cm.dst = r; cm.a = oR;
            cm.strIdx = mod_.internString(mem->membre);
            cm.regs = std::move(argRegs);
            curFn().emit(cm);
            return r;
        }
        // Direct identifier call: known user function (direct x86-64 `call rel32`!), variable closure, or builtin/class constructor
        if (auto id = std::dynamic_pointer_cast<IdentExpr>(app->cible)) {
            // Check named args reordering for known top-level functions
            auto reorderArgs = [&](const FuncSigInfo& sig) -> std::vector<int> {
                bool hasNamed = false;
                for (const auto& a : app->args) if (!a.nom.empty()) { hasNamed = true; break; }
                if (!hasNamed) {
                    std::vector<int> out;
                    for (const auto& a : app->args) out.push_back(emitExpr(a.valeur));
                    return out;
                }
                std::vector<ExprPtr> ordered(sig.paramNoms.size(), nullptr);
                size_t pos = 0;
                for (const auto& a : app->args) {
                    if (a.nom.empty()) {
                        if (pos < ordered.size()) ordered[pos++] = a.valeur;
                    } else {
                        for (size_t k = 0; k < sig.paramNoms.size(); ++k) {
                            if (sig.paramNoms[k] == a.nom) { ordered[k] = a.valeur; break; }
                        }
                    }
                }
                // Trim trailing nullptr, fill interior gaps with default expressions
                while (!ordered.empty() && !ordered.back()) ordered.pop_back();
                std::vector<int> out;
                for (size_t k = 0; k < ordered.size(); ++k) {
                    if (ordered[k]) out.push_back(emitExpr(ordered[k]));
                    else if (k < sig.defauts.size() && sig.defauts[k]) out.push_back(emitExpr(sig.defauts[k]));
                    else { int n = curFn().newReg(); IRInst c; c.op = IROp::CONST_NUL; c.dst = n; curFn().emit(c); out.push_back(n); }
                }
                return out;
            };

            // Check if local variable/param shadows top-level function
            VarBinding* localB = lookupLocal(id->nom);
            if (!localB || localB->isGlobal) {
                auto fit = topFuncs_.find(id->nom);
                if (fit != topFuncs_.end()) {
                    std::vector<int> argRegs = reorderArgs(fit->second);
                    int r = curFn().newReg();
                    IRInst cd; cd.op = IROp::CALL_DIRECT; cd.dst = r; cd.funcIdx = fit->second.funcIdx;
                    cd.regs = std::move(argRegs);
                    curFn().emit(cd);
                    return r;
                }
            }

            // Check struct named args construction
            auto sit = structFieldOrder_.find(id->nom);
            if (sit != structFieldOrder_.end()) {
                bool hasNamed = false;
                for (const auto& a : app->args) if (!a.nom.empty()) { hasNamed = true; break; }
                std::vector<int> argRegs;
                if (hasNamed) {
                    std::vector<ExprPtr> ordered(sit->second.size(), nullptr);
                    size_t pos = 0;
                    for (const auto& a : app->args) {
                        if (a.nom.empty()) { if (pos < ordered.size()) ordered[pos++] = a.valeur; }
                        else {
                            for (size_t k = 0; k < sit->second.size(); ++k)
                                if (sit->second[k] == a.nom) { ordered[k] = a.valeur; break; }
                        }
                    }
                    for (const auto& oe : ordered) {
                        if (oe) argRegs.push_back(emitExpr(oe));
                        else { int n = curFn().newReg(); IRInst c; c.op = IROp::CONST_NUL; c.dst = n; curFn().emit(c); argRegs.push_back(n); }
                    }
                } else {
                    for (const auto& a : app->args) argRegs.push_back(emitExpr(a.valeur));
                }
                int r = curFn().newReg();
                IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = r; cb.strIdx = mod_.internString(id->nom);
                cb.regs = std::move(argRegs);
                curFn().emit(cb);
                return r;
            }

            // If bound to a variable/closure (not a class/struct constructor)
            VarBinding* resolved = resolveVar(id->nom);
            if (resolved && !classNames_.count(id->nom)) {
                std::vector<int> argRegs = emitCallArgsWithKwargs(app->args);
                int calleeR = emitLoadVar(id->nom);
                int r = curFn().newReg();
                IRInst cv; cv.op = IROp::CALL_VAL; cv.dst = r; cv.a = calleeR; cv.regs = std::move(argRegs);
                curFn().emit(cv);
                return r;
            }

            // Builtin function or class constructor
            std::vector<int> argRegs = emitCallArgsWithKwargs(app->args);
            int r = curFn().newReg();
            IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = r; cb.strIdx = mod_.internString(id->nom);
            cb.regs = std::move(argRegs);
            curFn().emit(cb);
            return r;
        }

        // General callable expression: `get_fn()(1, 2)`
        int calleeR = emitExpr(app->cible);
        std::vector<int> argRegs = emitCallArgsWithKwargs(app->args);
        int r = curFn().newReg();
        IRInst cv; cv.op = IROp::CALL_VAL; cv.dst = r; cv.a = calleeR; cv.regs = std::move(argRegs);
        curFn().emit(cv);
        return r;
    }
    if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(expr)) {
        std::vector<int> caps;
        std::string iname = "lambda_" + std::to_string(lambdaCounter_++);
        int fidx = compileFunctionBody(iname, "<anonyme>", curCtx().fichier, lam->loc.ligne,
                                       lam->params, lam->blocCorps, lam->exprCorps, false, curCtx().classeCourante, caps);
        int r = curFn().newReg();
        IRInst mc; mc.op = IROp::MAKE_CLOSURE; mc.dst = r; mc.funcIdx = fidx;
        mc.strIdx = mod_.internString(iname);
        mc.immI = static_cast<int64_t>(lam->params.size());
        mc.regs = std::move(caps);
        curFn().emit(mc);
        return r;
    }
    if (auto sup = std::dynamic_pointer_cast<SuperExpr>(expr)) {
        int selfR = emitLoadVar("moi");
        std::vector<int> argRegs;
        for (const auto& a : sup->args) argRegs.push_back(emitExpr(a.valeur));
        int r = curFn().newReg();
        IRInst cs; cs.op = IROp::CALL_SUPER; cs.dst = r; cs.a = selfR;
        cs.strIdx = mod_.internString(curCtx().classeCourante);
        cs.strIdx2 = mod_.internString(sup->methode);
        cs.regs = std::move(argRegs);
        curFn().emit(cs);
        return r;
    }
    if (auto att = std::dynamic_pointer_cast<AttendreExpr>(expr)) {
        int vR = emitExpr(att->valeur);
        int r = curFn().newReg();
        IRInst cb; cb.op = IROp::CALL_BUILTIN; cb.dst = r; cb.strIdx = mod_.internString("attendre");
        cb.regs = {vR};
        curFn().emit(cb);
        return r;
    }
    if (auto ter = std::dynamic_pointer_cast<TernaireExpr>(expr)) {
        int resR = curFn().newReg();
        int condR = emitExpr(ter->condition);
        int falseLbl = curFn().newLabel();
        int endLbl = curFn().newLabel();
        IRInst jf; jf.op = IROp::JMP_IF_FALSE; jf.a = condR; jf.labelId = falseLbl; curFn().emit(jf);
        int tR = emitExpr(ter->siVrai);
        IRInst m1; m1.op = IROp::MOV; m1.dst = resR; m1.a = tR; curFn().emit(m1);
        IRInst je; je.op = IROp::JMP; je.labelId = endLbl; curFn().emit(je);
        IRInst lf; lf.op = IROp::LABEL; lf.labelId = falseLbl; curFn().emit(lf);
        int fR = emitExpr(ter->siFaux);
        IRInst m2; m2.op = IROp::MOV; m2.dst = resR; m2.a = fR; curFn().emit(m2);
        IRInst le; le.op = IROp::LABEL; le.labelId = endLbl; curFn().emit(le);
        return resR;
    }

    int r = curFn().newReg();
    IRInst c; c.op = IROp::CONST_NUL; c.dst = r; curFn().emit(c);
    return r;
}

} // namespace hexal
