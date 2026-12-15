#include "ai/ai_export.hpp"
#include "common/hx_version.hpp"

#include <sstream>

namespace hexal {

namespace {

const char* symKindName(SymbolKind k) {
    switch (k) {
        case SymbolKind::Variable: return "variable";
        case SymbolKind::Constante: return "constante";
        case SymbolKind::Fonction: return "fonction";
        case SymbolKind::Classe: return "classe";
        case SymbolKind::Structure: return "structure";
        case SymbolKind::Interface: return "interface";
        case SymbolKind::Enumeration: return "enumeration";
        case SymbolKind::Variante: return "variante";
        case SymbolKind::Champ: return "champ";
        case SymbolKind::Methode: return "methode";
        case SymbolKind::Parametre: return "parametre";
        case SymbolKind::Module: return "module";
        case SymbolKind::TypeAlias: return "type_alias";
    }
    return "inconnu";
}

const char* binOpStr(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+"; case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*"; case BinaryOp::Div: return "/";
        case BinaryOp::FloorDiv: return "//"; case BinaryOp::Mod: return "%";
        case BinaryOp::Pow: return "**"; case BinaryOp::Eq: return "==";
        case BinaryOp::Neq: return "!="; case BinaryOp::Lt: return "<";
        case BinaryOp::Le: return "<="; case BinaryOp::Gt: return ">";
        case BinaryOp::Ge: return ">="; case BinaryOp::Et: return "et";
        case BinaryOp::Ou: return "ou"; case BinaryOp::Dans: return "dans";
        case BinaryOp::PasDans: return "pas dans"; case BinaryOp::Coalesce: return "??";
    }
    return "?";
}

void writeLoc(std::ostringstream& o, const SourceLoc& l) {
    o << "\"ligne\":" << l.ligne << ",\"colonne\":" << l.colonne;
}

void writeTypeAnn(std::ostringstream& o, const TypeAnnotation& ta) {
    if (ta.estVide()) { o << "null"; return; }
    o << "{\"nom\":\"" << jsonEscape(ta.nom) << "\",\"optionnel\":" << (ta.estOptionnel ? "true" : "false") << "}";
}

void writeExpr(std::ostringstream& o, const ExprPtr& e);
void writeStmt(std::ostringstream& o, const StmtPtr& s);

void writeStmtList(std::ostringstream& o, const std::vector<StmtPtr>& list) {
    o << "[";
    for (size_t i = 0; i < list.size(); ++i) { if (i) o << ","; writeStmt(o, list[i]); }
    o << "]";
}

void writeExpr(std::ostringstream& o, const ExprPtr& e) {
    if (!e) { o << "null"; return; }
    o << "{";
    if (auto v = std::dynamic_pointer_cast<LitEntierExpr>(e)) {
        o << "\"noeud\":\"LitEntier\",\"valeur\":" << v->valeur << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<LitDecimalExpr>(e)) {
        o << "\"noeud\":\"LitDecimal\",\"valeur\":" << v->valeur << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<LitTexteExpr>(e)) {
        o << "\"noeud\":\"LitTexte\",\"valeur\":\"" << jsonEscape(v->valeur) << "\","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<LitBoolExpr>(e)) {
        o << "\"noeud\":\"LitBool\",\"valeur\":" << (v->valeur ? "true" : "false") << ","; writeLoc(o, v->loc);
    } else if (std::dynamic_pointer_cast<LitNulExpr>(e)) {
        o << "\"noeud\":\"LitNul\","; writeLoc(o, e->loc);
    } else if (auto v = std::dynamic_pointer_cast<IdentExpr>(e)) {
        o << "\"noeud\":\"Ident\",\"nom\":\"" << jsonEscape(v->nom) << "\","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<FTexteExpr>(e)) {
        o << "\"noeud\":\"FTexte\",\"parties\":[";
        for (size_t i = 0; i < v->parties.size(); ++i) { if (i) o << ","; writeExpr(o, v->parties[i]); }
        o << "],"; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<ListeExpr>(e)) {
        o << "\"noeud\":\"Liste\",\"elements\":[";
        for (size_t i = 0; i < v->elements.size(); ++i) { if (i) o << ","; writeExpr(o, v->elements[i]); }
        o << "],"; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<DicoExpr>(e)) {
        o << "\"noeud\":\"Dico\",\"taille\":" << v->paires.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<TupleExpr>(e)) {
        o << "\"noeud\":\"Tuple\",\"taille\":" << v->elements.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<EnsembleExpr>(e)) {
        o << "\"noeud\":\"Ensemble\",\"taille\":" << v->elements.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<UnaExpr>(e)) {
        o << "\"noeud\":\"Una\",\"operande\":"; writeExpr(o, v->operande); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<BinExpr>(e)) {
        o << "\"noeud\":\"Bin\",\"op\":\"" << binOpStr(v->op) << "\",\"gauche\":"; writeExpr(o, v->gauche);
        o << ",\"droite\":"; writeExpr(o, v->droite); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<AppelExpr>(e)) {
        o << "\"noeud\":\"Appel\",\"cible\":"; writeExpr(o, v->cible);
        o << ",\"arguments\":[";
        for (size_t i = 0; i < v->args.size(); ++i) {
            if (i) o << ",";
            o << "{\"nom\":\"" << jsonEscape(v->args[i].nom) << "\",\"valeur\":"; writeExpr(o, v->args[i].valeur); o << "}";
        }
        o << "],"; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<MembreExpr>(e)) {
        o << "\"noeud\":\"Membre\",\"objet\":"; writeExpr(o, v->objet);
        o << ",\"membre\":\"" << jsonEscape(v->membre) << "\","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<IndexExpr>(e)) {
        o << "\"noeud\":\"Index\",\"cible\":"; writeExpr(o, v->cible);
        o << ",\"indice\":"; writeExpr(o, v->indice); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<AttendreExpr>(e)) {
        o << "\"noeud\":\"Attendre\",\"valeur\":"; writeExpr(o, v->valeur); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<LambdaExpr>(e)) {
        o << "\"noeud\":\"Lambda\",\"nb_params\":" << v->params.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<TernaireExpr>(e)) {
        o << "\"noeud\":\"Ternaire\",\"condition\":"; writeExpr(o, v->condition); o << ","; writeLoc(o, v->loc);
    } else {
        o << "\"noeud\":\"Expr\","; writeLoc(o, e->loc);
    }
    o << "}";
}

void writeStmt(std::ostringstream& o, const StmtPtr& s) {
    if (!s) { o << "null"; return; }
    o << "{";
    if (auto v = std::dynamic_pointer_cast<VarDeclStmt>(s)) {
        o << "\"noeud\":\"VarDecl\",\"nom\":\"" << jsonEscape(v->nom)
          << "\",\"constante\":" << (v->estConstante ? "true" : "false")
          << ",\"type\":"; writeTypeAnn(o, v->type);
        o << ",\"valeur\":"; writeExpr(o, v->valeur); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<AssignStmt>(s)) {
        o << "\"noeud\":\"Affectation\",\"cible\":"; writeExpr(o, v->cible);
        o << ",\"valeur\":"; writeExpr(o, v->valeur); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<ExprStmt>(s)) {
        o << "\"noeud\":\"ExprStmt\",\"expr\":"; writeExpr(o, v->expr); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<FonctionStmt>(s)) {
        o << "\"noeud\":\"Fonction\",\"nom\":\"" << jsonEscape(v->nom)
          << "\",\"asynchrone\":" << (v->estAsynchrone ? "true" : "false")
          << ",\"parametres\":[";
        for (size_t i = 0; i < v->params.size(); ++i) {
            if (i) o << ",";
            o << "{\"nom\":\"" << jsonEscape(v->params[i].nom) << "\",\"type\":"; writeTypeAnn(o, v->params[i].type); o << "}";
        }
        o << "],\"type_retour\":"; writeTypeAnn(o, v->typeRetour);
        o << ",\"corps\":"; writeStmtList(o, v->corps); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<ClasseStmt>(s)) {
        o << "\"noeud\":\"Classe\",\"nom\":\"" << jsonEscape(v->nom)
          << "\",\"parent\":\"" << jsonEscape(v->parent)
          << "\",\"nb_champs\":" << v->champs.size()
          << ",\"nb_methodes\":" << v->methodes.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<StructureStmt>(s)) {
        o << "\"noeud\":\"Structure\",\"nom\":\"" << jsonEscape(v->nom)
          << "\",\"nb_champs\":" << v->champs.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<InterfaceStmt>(s)) {
        o << "\"noeud\":\"Interface\",\"nom\":\"" << jsonEscape(v->nom)
          << "\",\"nb_methodes\":" << v->methodes.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<EnumerationStmt>(s)) {
        o << "\"noeud\":\"Enumeration\",\"nom\":\"" << jsonEscape(v->nom)
          << "\",\"nb_variantes\":" << v->variantes.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<ImporterStmt>(s)) {
        o << "\"noeud\":\"Importer\",\"module\":\"" << jsonEscape(v->module)
          << "\",\"alias\":\"" << jsonEscape(v->alias)
          << "\",\"depuis\":" << (v->estDepuis ? "true" : "false") << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<SiStmt>(s)) {
        o << "\"noeud\":\"Si\",\"nb_branches\":" << v->branches.size()
          << ",\"a_sinon\":" << (!v->sinonCorps.empty() ? "true" : "false") << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<PourDansStmt>(s)) {
        o << "\"noeud\":\"PourDans\",\"variable\":\"" << jsonEscape(v->variable) << "\","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<PourCompteurStmt>(s)) {
        o << "\"noeud\":\"PourCompteur\",\"variable\":\"" << jsonEscape(v->variable) << "\","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<TantQueStmt>(s)) {
        o << "\"noeud\":\"TantQue\",\"condition\":"; writeExpr(o, v->condition); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<RepeterStmt>(s)) {
        o << "\"noeud\":\"Repeter\",\"fois\":"; writeExpr(o, v->fois); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<EssayerStmt>(s)) {
        o << "\"noeud\":\"Essayer\",\"nb_attrapers\":" << v->attrapers.size() << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<RetournerStmt>(s)) {
        o << "\"noeud\":\"Retourner\",\"valeur\":"; writeExpr(o, v->valeur); o << ","; writeLoc(o, v->loc);
    } else if (auto v = std::dynamic_pointer_cast<LeverStmt>(s)) {
        o << "\"noeud\":\"Lever\",\"expression\":"; writeExpr(o, v->expression); o << ","; writeLoc(o, v->loc);
    } else if (auto tst = std::dynamic_pointer_cast<TesterStmt>(s)) {
        o << "\"noeud\":\"Tester\",\"nom\":\"" << jsonEscape(tst->nom) << "\",\"corps\":"; writeStmtList(o, tst->corps); o << ","; writeLoc(o, tst->loc);
    } else if (auto ver = std::dynamic_pointer_cast<VerifierStmt>(s)) {
        o << "\"noeud\":\"Verifier\",\"condition\":"; writeExpr(o, ver->condition); o << ","; writeLoc(o, ver->loc);
    } else if (auto av = std::dynamic_pointer_cast<AvecStmt>(s)) {
        o << "\"noeud\":\"Avec\",\"variable\":\"" << jsonEscape(av->variable) << "\",\"ressource\":"; writeExpr(o, av->ressource); o << ","; writeLoc(o, av->loc);
    } else if (auto mac = std::dynamic_pointer_cast<MacroDeclStmt>(s)) {
        o << "\"noeud\":\"Macro\",\"nom\":\"" << jsonEscape(mac->nom) << "\",\"nb_params\":" << mac->params.size() << ","; writeLoc(o, mac->loc);
    } else if (std::dynamic_pointer_cast<ArreterStmt>(s)) {
        o << "\"noeud\":\"Arreter\","; writeLoc(o, s->loc);
    } else if (std::dynamic_pointer_cast<ContinuerStmt>(s)) {
        o << "\"noeud\":\"Continuer\","; writeLoc(o, s->loc);
    } else {
        o << "\"noeud\":\"Instruction\","; writeLoc(o, s->loc);
    }
    o << "}";
}

} // namespace

std::string exporterAstJson(const Programme& prog) {
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"type\":\"ast\","
      << "\"fichier\":\"" << jsonEscape(prog.fichier) << "\","
      << "\"instructions\":";
    writeStmtList(o, prog.instructions);
    o << "}";
    return o.str();
}

std::string exporterIrJson(const IRModule& ir) {
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"type\":\"ir\","
      << "\"nb_globales\":" << ir.globalCount << ","
      << "\"nb_chaines\":" << ir.strings.size() << ","
      << "\"fonctions\":[";
    for (size_t i = 0; i < ir.functions.size(); ++i) {
        if (i) o << ",";
        const auto& fn = ir.functions[i];
        o << "{\"nom\":\"" << jsonEscape(fn.nom)
          << "\",\"nb_registres\":" << fn.numRegs
          << ",\"nb_instructions\":" << fn.code.size()
          << ",\"fichier\":\"" << jsonEscape(fn.fichier) << "\"}";
    }
    o << "]}";
    return o.str();
}

std::string exporterTypesJson(const SemaResult& sema) {
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"type\":\"types\","
      << "\"symboles\":[";
    for (size_t i = 0; i < sema.symboles.size(); ++i) {
        if (i) o << ",";
        const auto& s = sema.symboles[i];
        o << "{"
          << "\"nom\":\"" << jsonEscape(s.nom) << "\","
          << "\"genre\":\"" << symKindName(s.kind) << "\","
          << "\"type\":\"" << jsonEscape(s.type ? s.type->toString() : "auto") << "\","
          << "\"constante\":" << (s.estConstante ? "true" : "false") << ","
          << "\"asynchrone\":" << (s.estAsynchrone ? "true" : "false") << ","
          << "\"fichier\":\"" << jsonEscape(s.defLoc.fichier) << "\","
          << "\"ligne\":" << s.defLoc.ligne << ","
          << "\"colonne\":" << s.defLoc.colonne << ","
          << "\"doc\":\"" << jsonEscape(s.doc) << "\""
          << "}";
    }
    o << "],\"classes\":[";
    size_t ci = 0;
    for (const auto& kv : sema.classes) {
        if (ci++) o << ",";
        const auto& cm = kv.second;
        o << "{\"nom\":\"" << jsonEscape(cm.nom) << "\",\"parent\":\"" << jsonEscape(cm.parent)
          << "\",\"structure\":" << (cm.estStructure ? "true" : "false")
          << ",\"champs\":[";
        for (size_t fi = 0; fi < cm.ordreChamps.size(); ++fi) {
            if (fi) o << ",";
            const auto& ch = cm.champs.at(cm.ordreChamps[fi]);
            o << "{\"nom\":\"" << jsonEscape(ch.nom) << "\",\"type\":\"" << jsonEscape(ch.type ? ch.type->toString() : "auto")
              << "\",\"prive\":" << (ch.estPrive ? "true" : "false") << "}";
        }
        o << "],\"methodes\":[";
        size_t mi = 0;
        for (const auto& mkv : cm.methodes) {
            if (mi++) o << ",";
            o << "{\"nom\":\"" << jsonEscape(mkv.first) << "\",\"type\":\""
              << jsonEscape(mkv.second.type ? mkv.second.type->toString() : "fonction") << "\"}";
        }
        o << "]}";
    }
    o << "],\"enums\":[";
    size_t ei = 0;
    for (const auto& kv : sema.enums) {
        if (ei++) o << ",";
        o << "{\"nom\":\"" << jsonEscape(kv.first) << "\",\"variantes\":[";
        size_t vi = 0;
        for (const auto& vkv : kv.second.variantes) {
            if (vi++) o << ",";
            o << "\"" << jsonEscape(vkv.first) << "\"";
        }
        o << "]}";
    }
    o << "]}";
    return o.str();
}

std::string exporterDiagnosticsJson(const DiagnosticList& diags,
                                    const std::unordered_map<std::string, std::string>& sources,
                                    DiagLang lang) {
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"type\":\"diagnostics\","
      << "\"langue\":\"" << diagLangCode(lang) << "\","
      << "\"nb_erreurs\":" << diags.nombreErreurs() << ","
      << "\"nb_avertissements\":" << diags.nombreAvertissements() << ","
      << "\"diagnostics\":[";
    const auto& list = diags.tous();
    for (size_t i = 0; i < list.size(); ++i) {
        if (i) o << ",";
        auto it = sources.find(list[i].loc.fichier);
        o << list[i].versJson(it != sources.end() ? it->second : "", lang);
    }
    o << "]}";
    return o.str();
}

std::string exporterAnalyseCompleteJson(const std::vector<LoadedModule>& mods,
                                        const SemaResult& sema,
                                        const SecurityReport& sec,
                                        const std::unordered_map<std::string, std::string>& sources,
                                        DiagLang lang) {
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"version_hexal\":\"" HEXAL_VERSION_STR "\","
      << "\"type\":\"analyse_complete\","
      << "\"valide\":" << (!sema.diags.contientErreurs() ? "true" : "false") << ","
      << "\"modules\":[";
    for (size_t i = 0; i < mods.size(); ++i) {
        if (i) o << ",";
        o << "{\"nom\":\"" << jsonEscape(mods[i].nom) << "\",\"chemin\":\"" << jsonEscape(mods[i].chemin) << "\"}";
    }
    o << "],";
    if (!mods.empty()) {
        o << "\"ast\":" << exporterAstJson(mods.back().ast) << ",";
    }
    o << "\"types\":" << exporterTypesJson(sema)
      << ",\"diagnostics\":" << exporterDiagnosticsJson(sema.diags, sources, lang)
      << ",\"securite\":" << sec.versJson()
      << "}";
    return o.str();
}

std::string exporterDocumentationJson(const std::string& filterModule) {
    const auto& stdlib = getStdlibSignatures();
    const auto& modNames = ModuleResolver::modulesStandards();
    std::ostringstream o;
    o << "{"
      << "\"schema_version\":\"" HEXAL_VERSION_STR "\","
      << "\"version_hexal\":\"" HEXAL_VERSION_STR "\","
      << "\"langue\":\"fr\","
      << "\"nb_modules_standard\":" << modNames.size() << ","
      << "\"modules\":{";
    size_t mi = 0;
    for (const auto& mname : modNames) {
        if (!filterModule.empty() && filterModule != mname) continue;
        if (mi++) o << ",";
        o << "\"" << jsonEscape(mname) << "\":[";
        auto it = stdlib.find(mname);
        if (it != stdlib.end()) {
            for (size_t fi = 0; fi < it->second.size(); ++fi) {
                if (fi) o << ",";
                const auto& sym = it->second[fi];
                o << "{"
                  << "\"nom\":\"" << jsonEscape(sym.nom) << "\","
                  << "\"type\":\"" << jsonEscape(sym.type ? sym.type->toString() : "auto") << "\","
                  << "\"min_args\":" << sym.minArgs << ","
                  << "\"max_args\":" << sym.maxArgs << ","
                  << "\"doc\":\"" << jsonEscape(sym.doc) << "\""
                  << "}";
            }
        }
        o << "]";
    }
    o << "},\"codes_erreur\":[";
    const auto& cat = getDiagCatalog();
    for (size_t i = 0; i < cat.size(); ++i) {
        if (i) o << ",";
        o << "{"
          << "\"code\":\"" << jsonEscape(cat[i].code) << "\","
          << "\"categorie\":\"" << jsonEscape(cat[i].categorieFr) << "\","
          << "\"titre_fr\":\"" << jsonEscape(cat[i].titreFr) << "\","
          << "\"titre_en\":\"" << jsonEscape(cat[i].titreEn) << "\","
          << "\"explication_fr\":\"" << jsonEscape(cat[i].explicationFr) << "\","
          << "\"action_fr\":\"" << jsonEscape(cat[i].actionFr) << "\""
          << "}";
    }
    o << "]}";
    return o.str();
}

} // namespace hexal
