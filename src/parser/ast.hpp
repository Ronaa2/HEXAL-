#pragma once

#include "common/diagnostic.hpp"
#include "lexer/token.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hexal {

struct TypeAnnotation {
    std::string nom; // empty means omitted / inferred
    std::vector<TypeAnnotation> argsGeneriques;
    bool estOptionnel = false;
    SourceLoc loc;

    bool estVide() const { return nom.empty(); }
    std::string toString() const {
        if (nom.empty()) return "auto";
        std::string r = nom;
        if (!argsGeneriques.empty()) {
            r += "<";
            for (size_t i = 0; i < argsGeneriques.size(); ++i) {
                if (i) r += ", ";
                r += argsGeneriques[i].toString();
            }
            r += ">";
        }
        if (estOptionnel) r += "?";
        return r;
    }
};

struct Expr;
struct Stmt;
using ExprPtr = std::shared_ptr<Expr>;
using StmtPtr = std::shared_ptr<Stmt>;

struct ParamDecl {
    std::string nom;
    TypeAnnotation type;
    ExprPtr defaut; // optional
    SourceLoc loc;
};

struct AppelArg {
    std::string nom; // empty if positional
    ExprPtr valeur;
    SourceLoc loc;
};

struct ChampDecl {
    std::string nom;
    TypeAnnotation type;
    ExprPtr defaut;
    bool estPrive = false;
    SourceLoc loc;
};

// ============================================================================
// Expressions
// ============================================================================

struct Expr {
    SourceLoc loc;
    virtual ~Expr() = default;
};

struct LitEntierExpr : Expr {
    int64_t valeur;
    LitEntierExpr(int64_t v, SourceLoc l) : valeur(v) { loc = std::move(l); }
};

struct LitDecimalExpr : Expr {
    double valeur;
    LitDecimalExpr(double v, SourceLoc l) : valeur(v) { loc = std::move(l); }
};

struct LitTexteExpr : Expr {
    std::string valeur;
    LitTexteExpr(std::string v, SourceLoc l) : valeur(std::move(v)) { loc = std::move(l); }
};

struct LitBoolExpr : Expr {
    bool valeur;
    LitBoolExpr(bool v, SourceLoc l) : valeur(v) { loc = std::move(l); }
};

struct LitNulExpr : Expr {
    explicit LitNulExpr(SourceLoc l) { loc = std::move(l); }
};

struct FTexteExpr : Expr {
    std::vector<ExprPtr> parties;
    FTexteExpr(std::vector<ExprPtr> p, SourceLoc l) : parties(std::move(p)) { loc = std::move(l); }
};

struct IdentExpr : Expr {
    std::string nom;
    IdentExpr(std::string n, SourceLoc l) : nom(std::move(n)) { loc = std::move(l); }
};

struct ListeExpr : Expr {
    std::vector<ExprPtr> elements;
    ListeExpr(std::vector<ExprPtr> e, SourceLoc l) : elements(std::move(e)) { loc = std::move(l); }
};

struct DicoExpr : Expr {
    std::vector<std::pair<ExprPtr, ExprPtr>> paires;
    DicoExpr(std::vector<std::pair<ExprPtr, ExprPtr>> p, SourceLoc l) : paires(std::move(p)) { loc = std::move(l); }
};

struct TupleExpr : Expr {
    std::vector<ExprPtr> elements;
    TupleExpr(std::vector<ExprPtr> e, SourceLoc l) : elements(std::move(e)) { loc = std::move(l); }
};

struct EnsembleExpr : Expr {
    std::vector<ExprPtr> elements;
    EnsembleExpr(std::vector<ExprPtr> e, SourceLoc l) : elements(std::move(e)) { loc = std::move(l); }
};

enum class UnaryOp { Neg, Plus, Non };

struct UnaExpr : Expr {
    UnaryOp op;
    ExprPtr operande;
    UnaExpr(UnaryOp o, ExprPtr e, SourceLoc l) : op(o), operande(std::move(e)) { loc = std::move(l); }
};

enum class BinaryOp {
    Add, Sub, Mul, Div, FloorDiv, Mod, Pow,
    Eq, Neq, Lt, Le, Gt, Ge,
    Et, Ou, Dans, PasDans, Coalesce
};

struct BinExpr : Expr {
    ExprPtr gauche;
    BinaryOp op;
    ExprPtr droite;
    BinExpr(ExprPtr g, BinaryOp o, ExprPtr d, SourceLoc l)
        : gauche(std::move(g)), op(o), droite(std::move(d)) { loc = std::move(l); }
};

struct AppelExpr : Expr {
    ExprPtr cible;
    std::vector<AppelArg> args;
    AppelExpr(ExprPtr c, std::vector<AppelArg> a, SourceLoc l)
        : cible(std::move(c)), args(std::move(a)) { loc = std::move(l); }
};

struct IndexExpr : Expr {
    ExprPtr cible;
    ExprPtr indice;
    IndexExpr(ExprPtr c, ExprPtr i, SourceLoc l)
        : cible(std::move(c)), indice(std::move(i)) { loc = std::move(l); }
};

struct SliceExpr : Expr {
    ExprPtr cible;
    ExprPtr debut; // optional
    ExprPtr fin;   // optional
    ExprPtr pas;   // optional
    SliceExpr(ExprPtr c, ExprPtr d, ExprPtr f, ExprPtr p, SourceLoc l)
        : cible(std::move(c)), debut(std::move(d)), fin(std::move(f)), pas(std::move(p)) { loc = std::move(l); }
};

struct MembreExpr : Expr {
    ExprPtr objet;
    std::string membre;
    MembreExpr(ExprPtr o, std::string m, SourceLoc l)
        : objet(std::move(o)), membre(std::move(m)) { loc = std::move(l); }
};

struct LambdaExpr : Expr {
    std::vector<ParamDecl> params;
    TypeAnnotation typeRetour;
    ExprPtr exprCorps; // if single expression `=> expr`
    std::vector<StmtPtr> blocCorps; // if block `fonction(...) ... fin`
    LambdaExpr(SourceLoc l) { loc = std::move(l); }
};

struct SuperExpr : Expr {
    std::string methode; // "constructeur" if called as super(...)
    std::vector<AppelArg> args;
    SuperExpr(std::string m, std::vector<AppelArg> a, SourceLoc l)
        : methode(std::move(m)), args(std::move(a)) { loc = std::move(l); }
};

struct TernaireExpr : Expr {
    ExprPtr condition;
    ExprPtr siVrai;
    ExprPtr siFaux;
    TernaireExpr(ExprPtr c, ExprPtr v, ExprPtr f, SourceLoc l)
        : condition(std::move(c)), siVrai(std::move(v)), siFaux(std::move(f)) { loc = std::move(l); }
};

struct AttendreExpr : Expr {
    ExprPtr valeur;
    AttendreExpr(ExprPtr v, SourceLoc l) : valeur(std::move(v)) { loc = std::move(l); }
};

// ============================================================================
// Statements
// ============================================================================

struct Stmt {
    SourceLoc loc;
    virtual ~Stmt() = default;
};

struct VarDeclStmt : Stmt {
    std::string nom;
    std::vector<std::string> destructuration; // non-empty if `variable (a, b) = ...`
    TypeAnnotation type;
    ExprPtr valeur;
    bool estConstante = false;
};

enum class AssignOp { Egal, PlusEgal, MoinsEgal, EtoileEgal, BarreEgal, BarreBarreEgal, PourcentEgal, EtoileEtoileEgal };

struct AssignStmt : Stmt {
    ExprPtr cible; // IdentExpr, IndexExpr, or MembreExpr
    AssignOp op = AssignOp::Egal;
    ExprPtr valeur;
};

struct ExprStmt : Stmt {
    ExprPtr expr;
    explicit ExprStmt(ExprPtr e) : expr(std::move(e)) { if (expr) loc = expr->loc; }
};

struct SiBranche {
    ExprPtr condition;
    std::vector<StmtPtr> corps;
    SourceLoc loc;
};

struct SiStmt : Stmt {
    std::vector<SiBranche> branches;
    std::vector<StmtPtr> sinonCorps;
};

struct RepeterStmt : Stmt {
    ExprPtr fois;
    std::vector<StmtPtr> corps;
};

struct TantQueStmt : Stmt {
    ExprPtr condition;
    std::vector<StmtPtr> corps;
};

struct PourDansStmt : Stmt {
    std::string variable;
    std::vector<std::string> destructuration; // e.g. pour (k, v) dans ...
    ExprPtr iterable;
    std::vector<StmtPtr> corps;
};

struct PourCompteurStmt : Stmt {
    std::string variable;
    ExprPtr debut;
    ExprPtr fin;
    ExprPtr pas; // optional
    std::vector<StmtPtr> corps;
};

enum class CasPatternKind {
    Valeur,    // expression literal or value equality (`cas 1`, `cas "a"`)
    Variante,  // `cas Succes(v)`, `cas Echec(e)`, `cas Forme.Cercle(r)`, `cas Aucun`
    Tuple,     // `cas (a, b)`
    Joker      // `cas _`
};

struct CasPattern {
    CasPatternKind kind = CasPatternKind::Valeur;
    ExprPtr expr;                        // for Valeur
    std::string enumNom;                 // optional enum qualifier (e.g. "Forme")
    std::string varianteNom;             // variant name (e.g. "Succes", "Cercle")
    std::vector<std::string> bindings;   // destructured variable names ("_" ignored)
    bool aParentheses = false;           // true if written with `(...)`
    SourceLoc loc;
};

struct SelonCas {
    std::vector<ExprPtr> motifs;         // kept for legacy simple motifs / AST compat
    std::vector<CasPattern> motifsAvances;
    ExprPtr garde;                       // optional `si <condition>` guard
    std::vector<StmtPtr> corps;
    SourceLoc loc;
};

struct SelonStmt : Stmt {
    ExprPtr sujet;
    std::vector<SelonCas> cas;
    std::vector<StmtPtr> defautCorps;
};

// Controlled compile-time macro declaration (HEXAL 3.1.0)
struct MacroDeclStmt : Stmt {
    std::string nom;
    std::vector<std::string> params;
    ExprPtr exprCorps;                   // `macro nom(a) => expr`
    std::vector<StmtPtr> blocCorps;      // `macro nom(a) ... fin`
};

// Native language test block & verification (HEXAL 3.1.0)
struct TesterStmt : Stmt {
    std::string nom;
    std::vector<StmtPtr> corps;
};

struct VerifierStmt : Stmt {
    ExprPtr condition;
    ExprPtr message; // optional
};

// Deterministic resource management block (HEXAL 3.1.0): `avec expr comme nom faire ... fin`
struct AvecStmt : Stmt {
    ExprPtr ressource;
    std::string variable;
    std::vector<StmtPtr> corps;
};

struct ArreterStmt : Stmt {};
struct ContinuerStmt : Stmt {};

struct RetournerStmt : Stmt {
    ExprPtr valeur; // optional
};

struct FonctionStmt : Stmt {
    std::string nom;
    std::vector<std::string> paramsGeneriques;
    std::vector<ParamDecl> params;
    TypeAnnotation typeRetour;
    std::vector<StmtPtr> corps;
    bool estPrive = false;
    bool estConstructeur = false;
    bool estAsynchrone = false;
};

struct ClasseStmt : Stmt {
    std::string nom;
    std::vector<std::string> paramsGeneriques;
    std::string parent;
    std::vector<std::string> interfaces;
    std::vector<ChampDecl> champs;
    std::shared_ptr<FonctionStmt> constructeur;
    std::vector<std::shared_ptr<FonctionStmt>> methodes;
};

struct StructureStmt : Stmt {
    std::string nom;
    std::vector<std::string> paramsGeneriques;
    std::vector<ChampDecl> champs;
    std::vector<std::shared_ptr<FonctionStmt>> methodes;
};

struct InterfaceMethodeSig {
    std::string nom;
    std::vector<ParamDecl> params;
    TypeAnnotation typeRetour;
    SourceLoc loc;
};

struct InterfaceStmt : Stmt {
    std::string nom;
    std::vector<InterfaceMethodeSig> methodes;
};

struct VarianteEnum {
    std::string nom;
    std::vector<ParamDecl> champs;
    SourceLoc loc;
};

struct EnumerationStmt : Stmt {
    std::string nom;
    std::vector<VarianteEnum> variantes;
};

struct TypeAliasStmt : Stmt {
    std::string nom;
    TypeAnnotation cible;
};

struct AttraperClause {
    std::string variable;
    std::string typeErreur; // empty means catch all
    std::vector<StmtPtr> corps;
    SourceLoc loc;
};

struct EssayerStmt : Stmt {
    std::vector<StmtPtr> corps;
    std::vector<AttraperClause> attrapers;
    std::vector<StmtPtr> enfinCorps;
};

struct LeverStmt : Stmt {
    ExprPtr expression;
};

struct ImportSymbole {
    std::string nom;
    std::string alias;
    SourceLoc loc;
};

struct ImporterStmt : Stmt {
    std::string module; // e.g. "math" or "utils.calcul"
    std::string alias;  // for `importer math comme m`
    bool estDepuis = false;
    std::vector<ImportSymbole> symboles; // for `depuis math importer racine, PI`
};

struct Programme {
    std::string fichier;
    std::vector<StmtPtr> instructions;
};

} // namespace hexal
