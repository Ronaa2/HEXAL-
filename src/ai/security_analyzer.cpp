#include "ai/security_analyzer.hpp"
#include "common/hx_version.hpp"
#include "common/utf8.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace hexal {

namespace {

bool isDynamicStringExpr(const ExprPtr& e) {
    if (!e) return false;
    if (std::dynamic_pointer_cast<LitTexteExpr>(e)) return false;
    if (std::dynamic_pointer_cast<FTexteExpr>(e)) return true;
    if (auto b = std::dynamic_pointer_cast<BinExpr>(e)) {
        if (b->op == BinaryOp::Add) return true;
    }
    if (std::dynamic_pointer_cast<IdentExpr>(e)) return true;
    if (std::dynamic_pointer_cast<AppelExpr>(e)) return true;
    return false;
}

bool looksLikeSecretVarName(const std::string& raw) {
    std::string low = utf8ToLower(raw);
    return low.find("secret") != std::string::npos ||
           low.find("password") != std::string::npos ||
           low.find("mot_de_passe") != std::string::npos ||
           low.find("api_key") != std::string::npos ||
           low.find("cle_api") != std::string::npos ||
           low.find("private_key") != std::string::npos ||
           low.find("cle_privee") != std::string::npos ||
           low.find("access_token") != std::string::npos;
}

bool looksLikeHardcodedSecretValue(const std::string& val) {
    if (val.size() < 8) return false;
    if (val.rfind("sk-", 0) == 0 || val.rfind("ghp_", 0) == 0 ||
        val.rfind("AIza", 0) == 0 || val.rfind("AKIA", 0) == 0 ||
        val.rfind("xoxb-", 0) == 0 || val.rfind("Bearer ", 0) == 0) {
        return true;
    }
    return false;
}

void addFinding(SecurityReport& rep, SecurityFinding f) {
    if (f.gravite == "critique") ++rep.critiques;
    else if (f.gravite == "haute") ++rep.hautes;
    else if (f.gravite == "moyenne") ++rep.moyennes;
    else ++rep.basses;
    rep.findings.push_back(std::move(f));
}

void scanExpr(const ExprPtr& e, SecurityReport& rep);

void scanStmts(const std::vector<StmtPtr>& stmts, SecurityReport& rep) {
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(s)) {
            if (auto lit = std::dynamic_pointer_cast<LitTexteExpr>(vd->valeur)) {
                if ((looksLikeSecretVarName(vd->nom) && lit->valeur.size() >= 6 &&
                     lit->valeur.find("TEST") == std::string::npos &&
                     lit->valeur.find("EXEMPLE") == std::string::npos) ||
                    looksLikeHardcodedSecretValue(lit->valeur)) {
                    addFinding(rep, {
                        "SEC001", "critique", "SECRET CODÉ EN DUR",
                        "La variable « " + vd->nom + " » contient un secret potentiel en clair dans le code source.",
                        "Utilise `auth.secret_env(\"NOM_VARIABLE\")` au lieu d'écrire une clé ou un mot de passe dans le code.",
                        vd->loc
                    });
                }
            }
            scanExpr(vd->valeur, rep);
        } else if (auto as = std::dynamic_pointer_cast<AssignStmt>(s)) {
            scanExpr(as->cible, rep);
            scanExpr(as->valeur, rep);
        } else if (auto es = std::dynamic_pointer_cast<ExprStmt>(s)) {
            scanExpr(es->expr, rep);
        } else if (auto si = std::dynamic_pointer_cast<SiStmt>(s)) {
            for (const auto& br : si->branches) { scanExpr(br.condition, rep); scanStmts(br.corps, rep); }
            scanStmts(si->sinonCorps, rep);
        } else if (auto repS = std::dynamic_pointer_cast<RepeterStmt>(s)) {
            scanExpr(repS->fois, rep); scanStmts(repS->corps, rep);
        } else if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(s)) {
            scanExpr(tq->condition, rep); scanStmts(tq->corps, rep);
        } else if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(s)) {
            scanExpr(pd->iterable, rep); scanStmts(pd->corps, rep);
        } else if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(s)) {
            scanExpr(pc->debut, rep); scanExpr(pc->fin, rep); scanExpr(pc->pas, rep); scanStmts(pc->corps, rep);
        } else if (auto sel = std::dynamic_pointer_cast<SelonStmt>(s)) {
            scanExpr(sel->sujet, rep);
            for (const auto& c : sel->cas) { for (const auto& m : c.motifs) scanExpr(m, rep); scanStmts(c.corps, rep); }
            scanStmts(sel->defautCorps, rep);
        } else if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
            scanStmts(fn->corps, rep);
        } else if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(s)) {
            if (cl->constructeur) scanStmts(cl->constructeur->corps, rep);
            for (const auto& m : cl->methodes) scanStmts(m->corps, rep);
        } else if (auto st = std::dynamic_pointer_cast<StructureStmt>(s)) {
            for (const auto& m : st->methodes) scanStmts(m->corps, rep);
        } else if (auto ess = std::dynamic_pointer_cast<EssayerStmt>(s)) {
            scanStmts(ess->corps, rep);
            for (const auto& at : ess->attrapers) {
                if (at.corps.empty()) {
                    addFinding(rep, {
                        "SEC007", "basse", "EXCEPTION IGNORÉE SILENCIEUSEMENT",
                        "Ce bloc `attraper` est vide et masque potentiellement une erreur de sécurité ou système.",
                        "Journalise l'erreur avec `journal.erreur(...)` ou gère explicitement l'échec.",
                        at.loc
                    });
                }
                scanStmts(at.corps, rep);
            }
            scanStmts(ess->enfinCorps, rep);
        } else if (auto ret = std::dynamic_pointer_cast<RetournerStmt>(s)) {
            scanExpr(ret->valeur, rep);
        } else if (auto lev = std::dynamic_pointer_cast<LeverStmt>(s)) {
            scanExpr(lev->expression, rep);
        }
    }
}

void scanExpr(const ExprPtr& e, SecurityReport& rep) {
    if (!e) return;
    if (auto lit = std::dynamic_pointer_cast<LitTexteExpr>(e)) {
        if (looksLikeHardcodedSecretValue(lit->valeur)) {
            addFinding(rep, {
                "SEC001", "critique", "JETON OU CLÉ API EN CLAIR",
                "Une chaîne littérale ressemble à un jeton API ou une clé secrète.",
                "Stocke ce secret dans une variable d'environnement et lis-le avec `auth.secret_env()`.",
                lit->loc
            });
        }
        return;
    }
    if (auto app = std::dynamic_pointer_cast<AppelExpr>(e)) {
        if (auto mem = std::dynamic_pointer_cast<MembreExpr>(app->cible)) {
            std::string objName;
            if (auto id = std::dynamic_pointer_cast<IdentExpr>(mem->objet)) objName = id->nom;

            // SEC002: Command injection risk
            if ((objName == "systeme" || objName == "processus") &&
                (mem->membre == "executer" || mem->membre == "lancer") &&
                !app->args.empty() && isDynamicStringExpr(app->args[0].valeur)) {
                addFinding(rep, {
                    "SEC002", "haute", "RISQUE D'INJECTION DE COMMANDE",
                    "Appel à `" + objName + "." + mem->membre + "` avec une chaîne dynamique ou interpolée.",
                    "Valide strictement toute entrée utilisateur avant de l'inclure dans une commande système.",
                    app->loc
                });
            }

            // SEC003: SQL injection risk
            if ((mem->membre == "executer" || mem->membre == "requete") &&
                objName != "systeme" && objName != "processus" && objName != "reseau" &&
                !app->args.empty()) {
                if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(app->args[0].valeur)) {
                    addFinding(rep, {
                        "SEC003", "haute", "RISQUE D'INJECTION SQL",
                        "Requête SQL construite par interpolation f-string dans `" + mem->membre + "()`.",
                        "Utilise toujours des requêtes préparées avec `?` et le second paramètre liste (ex: `bdd.requete(\"SELECT ... WHERE id = ?\", [id])`).",
                        app->loc
                    });
                } else if (auto bin = std::dynamic_pointer_cast<BinExpr>(app->args[0].valeur)) {
                    if (bin->op == BinaryOp::Add) {
                        addFinding(rep, {
                            "SEC003", "haute", "RISQUE D'INJECTION SQL",
                            "Requête SQL construite par concaténation `+` dans `" + mem->membre + "()`.",
                            "Remplace la concaténation par des paramètres liés `?`.",
                            app->loc
                        });
                    }
                }
            }

            // SEC004: Insecure HTTP (non-TLS) for external hosts
            if (objName == "reseau" &&
                (mem->membre == "get" || mem->membre == "post" || mem->membre == "put" ||
                 mem->membre == "patch" || mem->membre == "supprimer" || mem->membre == "telecharger") &&
                !app->args.empty()) {
                if (auto urlLit = std::dynamic_pointer_cast<LitTexteExpr>(app->args[0].valeur)) {
                    if (urlLit->valeur.rfind("http://", 0) == 0 &&
                        urlLit->valeur.find("127.0.0.1") == std::string::npos &&
                        urlLit->valeur.find("localhost") == std::string::npos) {
                        addFinding(rep, {
                            "SEC004", "moyenne", "COMMUNICATION HTTP NON CHIFFRÉE (SANS TLS)",
                            "Requête vers une URL externe en clair : « " + urlLit->valeur + " ».",
                            "Utilise `https://` pour protéger les données et en-têtes en transit.",
                            app->loc
                        });
                    }
                }
            }

            // SEC005: FFI native call audit notice
            if (objName == "ffi" && mem->membre == "charger") {
                addFinding(rep, {
                    "SEC005", "moyenne", "CHARGEMENT DYNAMIQUE FFI NATIF",
                    "Chargement d'une bibliothèque native externe via `ffi.charger()`.",
                    "Vérifie l'origine et la signature des bibliothèques natives chargées.",
                    app->loc
                });
            }

            // SEC006: Path traversal in literal or unchecked path
            if (objName == "fichiers" && !app->args.empty()) {
                if (auto pLit = std::dynamic_pointer_cast<LitTexteExpr>(app->args[0].valeur)) {
                    if (pLit->valeur.find("..") != std::string::npos) {
                        addFinding(rep, {
                            "SEC006", "haute", "TRAVERSÉE DE CHEMIN POTENTIELLE (PATH TRAVERSAL)",
                            "Le chemin « " + pLit->valeur + " » contient `..`.",
                            "Normalise le chemin avec `fichiers.chemin_absolu()` et vérifie qu'il reste dans le répertoire autorisé.",
                            app->loc
                        });
                    }
                }
            }
        }
        scanExpr(app->cible, rep);
        for (const auto& a : app->args) scanExpr(a.valeur, rep);
        return;
    }
    if (auto b = std::dynamic_pointer_cast<BinExpr>(e)) { scanExpr(b->gauche, rep); scanExpr(b->droite, rep); return; }
    if (auto u = std::dynamic_pointer_cast<UnaExpr>(e)) { scanExpr(u->operande, rep); return; }
    if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(e)) { for (const auto& p : ft->parties) scanExpr(p, rep); return; }
    if (auto l = std::dynamic_pointer_cast<ListeExpr>(e)) { for (const auto& x : l->elements) scanExpr(x, rep); return; }
    if (auto d = std::dynamic_pointer_cast<DicoExpr>(e)) { for (const auto& kv : d->paires) { scanExpr(kv.first, rep); scanExpr(kv.second, rep); } return; }
    if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(e)) {
        if (lam->exprCorps) scanExpr(lam->exprCorps, rep);
        else scanStmts(lam->blocCorps, rep);
        return;
    }
    if (auto ter = std::dynamic_pointer_cast<TernaireExpr>(e)) { scanExpr(ter->condition, rep); scanExpr(ter->siVrai, rep); scanExpr(ter->siFaux, rep); return; }
    if (auto att = std::dynamic_pointer_cast<AttendreExpr>(e)) { scanExpr(att->valeur, rep); return; }
}

} // namespace

SecurityReport analyserSecurite(const std::vector<LoadedModule>& modules) {
    SecurityReport rep;
    for (const auto& mod : modules) {
        scanStmts(mod.ast.instructions, rep);
    }
    return rep;
}

std::string SecurityReport::formaterTexte() const {
    std::ostringstream o;
    o << "=== RAPPORT D'ANALYSE DE SÉCURITÉ HEXAL 3.1 ===\n";
    if (findings.empty()) {
        o << "Aucune vulnérabilité détectée (" << findings.size() << " alerte).\n";
        return o.str();
    }
    o << "Alertes : " << findings.size()
      << " (critiques: " << critiques
      << ", hautes: " << hautes
      << ", moyennes: " << moyennes
      << ", basses: " << basses << ")\n\n";
    for (const auto& f : findings) {
        o << "[" << f.code << "] (" << f.gravite << ") " << f.titre << "\n"
          << "  Fichier : " << f.loc.fichier << ":" << f.loc.ligne << ":" << f.loc.colonne << "\n"
          << "  Détail  : " << f.message << "\n"
          << "  Conseil : " << f.recommandation << "\n\n";
    }
    return o.str();
}

std::string SecurityReport::versJson() const {
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"resume\":{"
      << "\"total\":" << findings.size() << ","
      << "\"critiques\":" << critiques << ","
      << "\"hautes\":" << hautes << ","
      << "\"moyennes\":" << moyennes << ","
      << "\"basses\":" << basses << "},"
      << "\"alertes\":[";
    for (size_t i = 0; i < findings.size(); ++i) {
        if (i) o << ",";
        const auto& f = findings[i];
        o << "{"
          << "\"code\":\"" << jsonEscape(f.code) << "\","
          << "\"gravite\":\"" << jsonEscape(f.gravite) << "\","
          << "\"titre\":\"" << jsonEscape(f.titre) << "\","
          << "\"message\":\"" << jsonEscape(f.message) << "\","
          << "\"recommandation\":\"" << jsonEscape(f.recommandation) << "\","
          << "\"fichier\":\"" << jsonEscape(f.loc.fichier) << "\","
          << "\"ligne\":" << f.loc.ligne << ","
          << "\"colonne\":" << f.loc.colonne
          << "}";
    }
    o << "]}";
    return o.str();
}

} // namespace hexal
