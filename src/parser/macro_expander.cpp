#include "parser/macro_expander.hpp"

#include <unordered_map>
#include <unordered_set>

namespace hexal {

namespace {

using SubstMap = std::unordered_map<std::string, ExprPtr>;
using MacroTable = std::unordered_map<std::string, std::shared_ptr<MacroDeclStmt>>;

struct ExpanderCtx {
    MacroTable macros;
    DiagnosticList& diags;
    int uniqueId = 0;

    ExprPtr cloneExpr(const ExprPtr& e, const SubstMap& subst,
                      const std::unordered_map<std::string, std::string>& rename, int depth);
    StmtPtr cloneStmt(const StmtPtr& s, const SubstMap& subst,
                      const std::unordered_map<std::string, std::string>& rename, int depth,
                      std::vector<StmtPtr>& outList);
    void expandStmts(const std::vector<StmtPtr>& in, std::vector<StmtPtr>& out,
                     const SubstMap& subst,
                     const std::unordered_map<std::string, std::string>& rename, int depth);
};

ExprPtr ExpanderCtx::cloneExpr(const ExprPtr& e, const SubstMap& subst,
                               const std::unordered_map<std::string, std::string>& rename, int depth) {
    if (!e) return nullptr;
    if (auto id = std::dynamic_pointer_cast<IdentExpr>(e)) {
        auto sit = subst.find(id->nom);
        if (sit != subst.end()) {
            // Re-clone substituted argument expression cleanly
            return cloneExpr(sit->second, {}, {}, depth);
        }
        auto rit = rename.find(id->nom);
        if (rit != rename.end()) {
            return std::make_shared<IdentExpr>(rit->second, id->loc);
        }
        return std::make_shared<IdentExpr>(id->nom, id->loc);
    }
    if (auto li = std::dynamic_pointer_cast<LitEntierExpr>(e)) return std::make_shared<LitEntierExpr>(li->valeur, li->loc);
    if (auto ld = std::dynamic_pointer_cast<LitDecimalExpr>(e)) return std::make_shared<LitDecimalExpr>(ld->valeur, ld->loc);
    if (auto ls = std::dynamic_pointer_cast<LitTexteExpr>(e)) return std::make_shared<LitTexteExpr>(ls->valeur, ls->loc);
    if (auto lb = std::dynamic_pointer_cast<LitBoolExpr>(e)) return std::make_shared<LitBoolExpr>(lb->valeur, lb->loc);
    if (std::dynamic_pointer_cast<LitNulExpr>(e)) return std::make_shared<LitNulExpr>(e->loc);
    if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(e)) {
        std::vector<ExprPtr> parts;
        for (const auto& p : ft->parties) parts.push_back(cloneExpr(p, subst, rename, depth));
        return std::make_shared<FTexteExpr>(std::move(parts), ft->loc);
    }
    if (auto lst = std::dynamic_pointer_cast<ListeExpr>(e)) {
        std::vector<ExprPtr> els;
        for (const auto& x : lst->elements) els.push_back(cloneExpr(x, subst, rename, depth));
        return std::make_shared<ListeExpr>(std::move(els), lst->loc);
    }
    if (auto dic = std::dynamic_pointer_cast<DicoExpr>(e)) {
        std::vector<std::pair<ExprPtr, ExprPtr>> ps;
        for (const auto& kv : dic->paires)
            ps.emplace_back(cloneExpr(kv.first, subst, rename, depth), cloneExpr(kv.second, subst, rename, depth));
        return std::make_shared<DicoExpr>(std::move(ps), dic->loc);
    }
    if (auto tup = std::dynamic_pointer_cast<TupleExpr>(e)) {
        std::vector<ExprPtr> els;
        for (const auto& x : tup->elements) els.push_back(cloneExpr(x, subst, rename, depth));
        return std::make_shared<TupleExpr>(std::move(els), tup->loc);
    }
    if (auto ens = std::dynamic_pointer_cast<EnsembleExpr>(e)) {
        std::vector<ExprPtr> els;
        for (const auto& x : ens->elements) els.push_back(cloneExpr(x, subst, rename, depth));
        return std::make_shared<EnsembleExpr>(std::move(els), ens->loc);
    }
    if (auto una = std::dynamic_pointer_cast<UnaExpr>(e)) {
        return std::make_shared<UnaExpr>(una->op, cloneExpr(una->operande, subst, rename, depth), una->loc);
    }
    if (auto bin = std::dynamic_pointer_cast<BinExpr>(e)) {
        return std::make_shared<BinExpr>(cloneExpr(bin->gauche, subst, rename, depth), bin->op,
                                         cloneExpr(bin->droite, subst, rename, depth), bin->loc);
    }
    if (auto ix = std::dynamic_pointer_cast<IndexExpr>(e)) {
        return std::make_shared<IndexExpr>(cloneExpr(ix->cible, subst, rename, depth),
                                           cloneExpr(ix->indice, subst, rename, depth), ix->loc);
    }
    if (auto sl = std::dynamic_pointer_cast<SliceExpr>(e)) {
        return std::make_shared<SliceExpr>(cloneExpr(sl->cible, subst, rename, depth),
                                           cloneExpr(sl->debut, subst, rename, depth),
                                           cloneExpr(sl->fin, subst, rename, depth),
                                           cloneExpr(sl->pas, subst, rename, depth), sl->loc);
    }
    if (auto mem = std::dynamic_pointer_cast<MembreExpr>(e)) {
        return std::make_shared<MembreExpr>(cloneExpr(mem->objet, subst, rename, depth), mem->membre, mem->loc);
    }
    if (auto ter = std::dynamic_pointer_cast<TernaireExpr>(e)) {
        return std::make_shared<TernaireExpr>(cloneExpr(ter->condition, subst, rename, depth),
                                              cloneExpr(ter->siVrai, subst, rename, depth),
                                              cloneExpr(ter->siFaux, subst, rename, depth), ter->loc);
    }
    if (auto att = std::dynamic_pointer_cast<AttendreExpr>(e)) {
        return std::make_shared<AttendreExpr>(cloneExpr(att->valeur, subst, rename, depth), att->loc);
    }
    if (auto sup = std::dynamic_pointer_cast<SuperExpr>(e)) {
        std::vector<AppelArg> args;
        for (const auto& a : sup->args) args.push_back({a.nom, cloneExpr(a.valeur, subst, rename, depth), a.loc});
        return std::make_shared<SuperExpr>(sup->methode, std::move(args), sup->loc);
    }
    if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(e)) {
        auto nl = std::make_shared<LambdaExpr>(lam->loc);
        nl->typeRetour = lam->typeRetour;
        auto innerSubst = subst;
        auto innerRename = rename;
        for (const auto& p : lam->params) {
            ParamDecl np = p;
            np.defaut = cloneExpr(p.defaut, subst, rename, depth);
            nl->params.push_back(std::move(np));
            innerSubst.erase(p.nom);
            innerRename.erase(p.nom);
        }
        if (lam->exprCorps) nl->exprCorps = cloneExpr(lam->exprCorps, innerSubst, innerRename, depth);
        else expandStmts(lam->blocCorps, nl->blocCorps, innerSubst, innerRename, depth);
        return nl;
    }
    if (auto app = std::dynamic_pointer_cast<AppelExpr>(e)) {
        // Check expression macro expansion
        if (auto id = std::dynamic_pointer_cast<IdentExpr>(app->cible)) {
            auto mit = macros.find(id->nom);
            if (mit != macros.end()) {
                const auto& mac = mit->second;
                if (depth >= MacroExpander::MAX_MACRO_DEPTH) {
                    diags.erreur("E2015",
                        "Profondeur maximale d'expansion de macro dépassée (" +
                        std::to_string(MacroExpander::MAX_MACRO_DEPTH) + ") lors de l'appel à « " + id->nom + " ».",
                        app->loc,
                        "Vérifie que tes macros ne s'appellent pas récursivement sans fin.");
                    return std::make_shared<LitNulExpr>(app->loc);
                }
                if (app->args.size() != mac->params.size()) {
                    diags.erreur("E2016",
                        "La macro « " + mac->nom + " » attend " + std::to_string(mac->params.size()) +
                        " argument(s), mais en a reçu " + std::to_string(app->args.size()) + ".",
                        app->loc,
                        "Ajuste le nombre d'arguments passés à la macro.");
                    return std::make_shared<LitNulExpr>(app->loc);
                }
                if (!mac->exprCorps) {
                    diags.erreur("E2017",
                        "La macro de bloc « " + mac->nom + " » ne peut pas être utilisée comme expression.",
                        app->loc,
                        "Utilise une macro d'expression (`macro " + mac->nom + "(...) => ...`) ou appelle-la comme instruction.");
                    return std::make_shared<LitNulExpr>(app->loc);
                }
                SubstMap macSubst;
                for (size_t i = 0; i < mac->params.size(); ++i) {
                    macSubst[mac->params[i]] = cloneExpr(app->args[i].valeur, subst, rename, depth);
                }
                return cloneExpr(mac->exprCorps, macSubst, {}, depth + 1);
            }
        }
        std::vector<AppelArg> args;
        for (const auto& a : app->args) args.push_back({a.nom, cloneExpr(a.valeur, subst, rename, depth), a.loc});
        return std::make_shared<AppelExpr>(cloneExpr(app->cible, subst, rename, depth), std::move(args), app->loc);
    }
    return e;
}

void ExpanderCtx::expandStmts(const std::vector<StmtPtr>& in, std::vector<StmtPtr>& out,
                              const SubstMap& subst,
                              const std::unordered_map<std::string, std::string>& rename, int depth) {
    auto curRename = rename;
    for (const auto& s : in) {
        if (!s) continue;
        // Skip macro declarations from executable statement output (registered in pass 1)
        if (std::dynamic_pointer_cast<MacroDeclStmt>(s)) continue;

        // Check block macro invocation as statement: `ma_macro(a, b)`
        if (auto es = std::dynamic_pointer_cast<ExprStmt>(s)) {
            if (auto app = std::dynamic_pointer_cast<AppelExpr>(es->expr)) {
                if (auto id = std::dynamic_pointer_cast<IdentExpr>(app->cible)) {
                    auto mit = macros.find(id->nom);
                    if (mit != macros.end() && !mit->second->exprCorps) {
                        const auto& mac = mit->second;
                        if (depth >= MacroExpander::MAX_MACRO_DEPTH) {
                            diags.erreur("E2015",
                                "Profondeur maximale d'expansion de macro dépassée (" +
                                std::to_string(MacroExpander::MAX_MACRO_DEPTH) + ") lors de l'appel à « " + id->nom + " ».",
                                app->loc,
                                "Vérifie que tes macros ne s'appellent pas récursivement sans fin.");
                            continue;
                        }
                        if (app->args.size() != mac->params.size()) {
                            diags.erreur("E2016",
                                "La macro « " + mac->nom + " » attend " + std::to_string(mac->params.size()) +
                                " argument(s), mais en a reçu " + std::to_string(app->args.size()) + ".",
                                app->loc,
                                "Ajuste le nombre d'arguments passés à la macro.");
                            continue;
                        }
                        SubstMap macSubst;
                        for (size_t i = 0; i < mac->params.size(); ++i) {
                            macSubst[mac->params[i]] = cloneExpr(app->args[i].valeur, subst, curRename, depth);
                        }
                        // Hygienic renaming of local variables declared directly in the macro body
                        std::unordered_map<std::string, std::string> hygRename;
                        int uid = ++uniqueId;
                        for (const auto& ms : mac->blocCorps) {
                            if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(ms)) {
                                if (!vd->nom.empty() && !macSubst.count(vd->nom)) {
                                    hygRename[vd->nom] = "__mac_" + mac->nom + "_" + std::to_string(uid) + "_" + vd->nom;
                                }
                            }
                        }
                        expandStmts(mac->blocCorps, out, macSubst, hygRename, depth + 1);
                        continue;
                    }
                }
            }
        }

        cloneStmt(s, subst, curRename, depth, out);
    }
}

StmtPtr ExpanderCtx::cloneStmt(const StmtPtr& s, const SubstMap& subst,
                               const std::unordered_map<std::string, std::string>& rename, int depth,
                               std::vector<StmtPtr>& outList) {
    if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(s)) {
        auto nv = std::make_shared<VarDeclStmt>(*vd);
        auto rit = rename.find(nv->nom);
        if (rit != rename.end()) nv->nom = rit->second;
        nv->valeur = cloneExpr(vd->valeur, subst, rename, depth);
        outList.push_back(nv);
        return nv;
    }
    if (auto as = std::dynamic_pointer_cast<AssignStmt>(s)) {
        auto na = std::make_shared<AssignStmt>(*as);
        na->cible = cloneExpr(as->cible, subst, rename, depth);
        na->valeur = cloneExpr(as->valeur, subst, rename, depth);
        outList.push_back(na);
        return na;
    }
    if (auto es = std::dynamic_pointer_cast<ExprStmt>(s)) {
        auto ne = std::make_shared<ExprStmt>(cloneExpr(es->expr, subst, rename, depth));
        ne->loc = es->loc;
        outList.push_back(ne);
        return ne;
    }
    if (auto si = std::dynamic_pointer_cast<SiStmt>(s)) {
        auto ns = std::make_shared<SiStmt>();
        ns->loc = si->loc;
        for (const auto& br : si->branches) {
            SiBranche nb;
            nb.loc = br.loc;
            nb.condition = cloneExpr(br.condition, subst, rename, depth);
            expandStmts(br.corps, nb.corps, subst, rename, depth);
            ns->branches.push_back(std::move(nb));
        }
        expandStmts(si->sinonCorps, ns->sinonCorps, subst, rename, depth);
        outList.push_back(ns);
        return ns;
    }
    if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(s)) {
        auto nr = std::make_shared<RepeterStmt>();
        nr->loc = rep->loc;
        nr->fois = cloneExpr(rep->fois, subst, rename, depth);
        expandStmts(rep->corps, nr->corps, subst, rename, depth);
        outList.push_back(nr);
        return nr;
    }
    if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(s)) {
        auto nt = std::make_shared<TantQueStmt>();
        nt->loc = tq->loc;
        nt->condition = cloneExpr(tq->condition, subst, rename, depth);
        expandStmts(tq->corps, nt->corps, subst, rename, depth);
        outList.push_back(nt);
        return nt;
    }
    if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(s)) {
        auto np = std::make_shared<PourDansStmt>();
        np->loc = pd->loc;
        np->variable = pd->variable;
        np->destructuration = pd->destructuration;
        np->iterable = cloneExpr(pd->iterable, subst, rename, depth);
        expandStmts(pd->corps, np->corps, subst, rename, depth);
        outList.push_back(np);
        return np;
    }
    if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(s)) {
        auto np = std::make_shared<PourCompteurStmt>();
        np->loc = pc->loc;
        np->variable = pc->variable;
        np->debut = cloneExpr(pc->debut, subst, rename, depth);
        np->fin = cloneExpr(pc->fin, subst, rename, depth);
        np->pas = cloneExpr(pc->pas, subst, rename, depth);
        expandStmts(pc->corps, np->corps, subst, rename, depth);
        outList.push_back(np);
        return np;
    }
    if (auto sel = std::dynamic_pointer_cast<SelonStmt>(s)) {
        auto ns = std::make_shared<SelonStmt>();
        ns->loc = sel->loc;
        ns->sujet = cloneExpr(sel->sujet, subst, rename, depth);
        for (const auto& cas : sel->cas) {
            SelonCas nc;
            nc.loc = cas.loc;
            for (const auto& m : cas.motifs) nc.motifs.push_back(cloneExpr(m, subst, rename, depth));
            for (const auto& mp : cas.motifsAvances) {
                CasPattern cp = mp;
                if (cp.expr) cp.expr = cloneExpr(mp.expr, subst, rename, depth);
                nc.motifsAvances.push_back(std::move(cp));
            }
            nc.garde = cloneExpr(cas.garde, subst, rename, depth);
            expandStmts(cas.corps, nc.corps, subst, rename, depth);
            ns->cas.push_back(std::move(nc));
        }
        expandStmts(sel->defautCorps, ns->defautCorps, subst, rename, depth);
        outList.push_back(ns);
        return ns;
    }
    if (auto ret = std::dynamic_pointer_cast<RetournerStmt>(s)) {
        auto nr = std::make_shared<RetournerStmt>();
        nr->loc = ret->loc;
        nr->valeur = cloneExpr(ret->valeur, subst, rename, depth);
        outList.push_back(nr);
        return nr;
    }
    if (auto lev = std::dynamic_pointer_cast<LeverStmt>(s)) {
        auto nl = std::make_shared<LeverStmt>();
        nl->loc = lev->loc;
        nl->expression = cloneExpr(lev->expression, subst, rename, depth);
        outList.push_back(nl);
        return nl;
    }
    if (auto ess = std::dynamic_pointer_cast<EssayerStmt>(s)) {
        auto ne = std::make_shared<EssayerStmt>();
        ne->loc = ess->loc;
        expandStmts(ess->corps, ne->corps, subst, rename, depth);
        for (const auto& cl : ess->attrapers) {
            AttraperClause ncl = cl;
            ncl.corps.clear();
            expandStmts(cl.corps, ncl.corps, subst, rename, depth);
            ne->attrapers.push_back(std::move(ncl));
        }
        expandStmts(ess->enfinCorps, ne->enfinCorps, subst, rename, depth);
        outList.push_back(ne);
        return ne;
    }
    if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
        auto nf = std::make_shared<FonctionStmt>(*fn);
        nf->corps.clear();
        for (auto& p : nf->params) p.defaut = cloneExpr(p.defaut, subst, rename, depth);
        expandStmts(fn->corps, nf->corps, subst, rename, depth);
        outList.push_back(nf);
        return nf;
    }
    if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(s)) {
        auto nc = std::make_shared<ClasseStmt>(*cl);
        for (auto& ch : nc->champs) ch.defaut = cloneExpr(ch.defaut, subst, rename, depth);
        if (cl->constructeur) {
            std::vector<StmtPtr> tmp;
            cloneStmt(cl->constructeur, subst, rename, depth, tmp);
            nc->constructeur = std::static_pointer_cast<FonctionStmt>(tmp.front());
        }
        nc->methodes.clear();
        for (const auto& m : cl->methodes) {
            std::vector<StmtPtr> tmp;
            cloneStmt(m, subst, rename, depth, tmp);
            nc->methodes.push_back(std::static_pointer_cast<FonctionStmt>(tmp.front()));
        }
        outList.push_back(nc);
        return nc;
    }
    if (auto st = std::dynamic_pointer_cast<StructureStmt>(s)) {
        auto ns = std::make_shared<StructureStmt>(*st);
        for (auto& ch : ns->champs) ch.defaut = cloneExpr(ch.defaut, subst, rename, depth);
        ns->methodes.clear();
        for (const auto& m : st->methodes) {
            std::vector<StmtPtr> tmp;
            cloneStmt(m, subst, rename, depth, tmp);
            ns->methodes.push_back(std::static_pointer_cast<FonctionStmt>(tmp.front()));
        }
        outList.push_back(ns);
        return ns;
    }
    if (auto tst = std::dynamic_pointer_cast<TesterStmt>(s)) {
        auto nt = std::make_shared<TesterStmt>();
        nt->loc = tst->loc;
        nt->nom = tst->nom;
        expandStmts(tst->corps, nt->corps, subst, rename, depth);
        outList.push_back(nt);
        return nt;
    }
    if (auto ver = std::dynamic_pointer_cast<VerifierStmt>(s)) {
        auto nv = std::make_shared<VerifierStmt>();
        nv->loc = ver->loc;
        nv->condition = cloneExpr(ver->condition, subst, rename, depth);
        nv->message = cloneExpr(ver->message, subst, rename, depth);
        outList.push_back(nv);
        return nv;
    }
    if (auto av = std::dynamic_pointer_cast<AvecStmt>(s)) {
        auto na = std::make_shared<AvecStmt>();
        na->loc = av->loc;
        na->variable = av->variable;
        na->ressource = cloneExpr(av->ressource, subst, rename, depth);
        expandStmts(av->corps, na->corps, subst, rename, depth);
        outList.push_back(na);
        return na;
    }
    outList.push_back(s);
    return s;
}

} // namespace

void MacroExpander::etendre(Programme& prog, DiagnosticList& diags) {
    ExpanderCtx ctx{{}, diags, 0};
    for (const auto& s : prog.instructions) {
        if (auto mac = std::dynamic_pointer_cast<MacroDeclStmt>(s)) {
            ctx.macros[mac->nom] = mac;
        }
    }
    if (ctx.macros.empty()) return;

    std::vector<StmtPtr> expanded;
    ctx.expandStmts(prog.instructions, expanded, {}, {}, 0);
    prog.instructions = std::move(expanded);
}

} // namespace hexal
