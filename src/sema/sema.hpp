#pragma once

#include "common/diagnostic.hpp"
#include "parser/ast.hpp"
#include "sema/modules.hpp"
#include "sema/types.hpp"

#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hexal {

enum class SymbolKind {
    Variable,
    Constante,
    Fonction,
    Classe,
    Structure,
    Interface,
    Enumeration,
    Variante,
    Champ,
    Methode,
    Parametre,
    Module,
    TypeAlias
};

struct SymbolEntry {
    std::string nom;
    SymbolKind kind = SymbolKind::Variable;
    TypePtr type;
    bool estConstante = false;
    bool estPrive = false;
    SourceLoc defLoc;
    std::string doc;
    // For functions: param names & min/max arity
    std::vector<std::string> paramNoms;
    size_t minArgs = 0;
    size_t maxArgs = 0;
    bool estAsynchrone = false;
    bool estUtilise = false;
};

struct SymbolRef {
    std::string nom;
    SourceLoc useLoc;
    SourceLoc defLoc;
    TypePtr type;
    SymbolKind kind = SymbolKind::Variable;
    std::string doc;
};

struct ClassMeta {
    std::string nom;
    std::string parent;
    bool estStructure = false;
    std::vector<std::string> interfaces;
    std::unordered_map<std::string, SymbolEntry> champs;
    std::unordered_map<std::string, SymbolEntry> methodes;
    std::vector<std::string> ordreChamps;
    SourceLoc defLoc;
};

struct InterfaceMeta {
    std::string nom;
    std::unordered_map<std::string, InterfaceMethodeSig> methodes;
    SourceLoc defLoc;
};

struct EnumMeta {
    std::string nom;
    std::unordered_map<std::string, VarianteEnum> variantes;
    SourceLoc defLoc;
};

struct SemaResult {
    DiagnosticList diags;
    std::vector<SymbolEntry> symboles;
    std::vector<SymbolRef> references;
    std::unordered_map<std::string, ClassMeta> classes;
    std::unordered_map<std::string, InterfaceMeta> interfaces;
    std::unordered_map<std::string, EnumMeta> enums;
    std::unordered_map<std::string, std::unordered_map<std::string, SymbolEntry>> modulesExports;
};

// Returns metadata about stdlib module exports (shared by Sema and LSP)
const std::unordered_map<std::string, std::vector<SymbolEntry>>& getStdlibSignatures();

class SemanticAnalyzer {
public:
    SemaResult analyserModules(const std::vector<LoadedModule>& modules);
    SemaResult analyserProgramme(const Programme& prog);

private:
    struct Scope {
        std::unordered_map<std::string, SymbolEntry> vars;
        std::unordered_map<std::string, SymbolEntry> modules;
    };

    SemaResult res_;
    std::vector<Scope> scopes_;
    std::unordered_map<std::string, TypePtr> typeAliases_;
    std::unordered_set<std::string> genericParamsActifs_;
    std::string classeCourante_;
    TypePtr retourCourant_;
    int profondeurBoucle_ = 0;
    int profondeurFonction_ = 0;
    std::unordered_set<std::string> globalesMutables_;
    std::unordered_map<std::string, SourceLoc> ressourcesScope_;
    std::unordered_set<std::string> ressourcesFermees_;

    void verifierImportsInutilisesScope();
    void verifierRessourcesNonLiberees();
    void verifierRisqueConcurrence(const std::shared_ptr<LambdaExpr>& lam, const SourceLoc& callLoc);

    void pushScope() { scopes_.emplace_back(); }
    void popScope() { if (!scopes_.empty()) scopes_.pop_back(); }
    void verifierVariablesInutiliseesScope();
    std::vector<std::string> nomsVisibles() const;
    std::vector<std::string> nomsTypesVisibles() const;
    void ajouterErreurAvecSuggestion(const std::string& code, const std::string& msg,
                                     const SourceLoc& loc, const std::string& mauvaisNom,
                                     const std::vector<std::string>& candidats,
                                     const std::string& fallbackConseil = "");
    void definir(const SymbolEntry& sym);
    SymbolEntry* chercher(const std::string& nom);
    SymbolEntry* chercherModule(const std::string& nom);
    static bool estConversionNative(const std::string& nom);
    void collecterChampsMoi(const std::vector<StmtPtr>& stmts, ClassMeta& cm);
    void enregistrerRef(const std::string& nom, const SourceLoc& loc, const SymbolEntry& sym);

    TypePtr resoudreType(const TypeAnnotation& ta);
    bool typesCompatibles(const TypePtr& attendu, const TypePtr& obtenu) const;
    bool estSousClasse(const std::string& sub, const std::string& base) const;
    SymbolEntry* chercherChamp(const std::string& cname, const std::string& champ, std::string* ownerOut = nullptr);
    SymbolEntry* chercherMethode(const std::string& cname, const std::string& meth, std::string* ownerOut = nullptr);

    void initBuiltins();
    void preEnregistrerDeclarations(const std::vector<StmtPtr>& stmts);
    void verifierBloc(const std::vector<StmtPtr>& stmts);
    void verifierStmt(const StmtPtr& stmt);
    TypePtr verifierExpr(const ExprPtr& expr);
    void verifierFonction(const std::shared_ptr<FonctionStmt>& f, bool estMethode = false);
};

} // namespace hexal
