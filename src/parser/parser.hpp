#pragma once

#include "common/diagnostic.hpp"
#include "lexer/token.hpp"
#include "parser/ast.hpp"

#include <string>
#include <vector>

namespace hexal {

class Parser {
public:
    Parser(std::vector<Token> tokens, std::string fichier = "<source>", DiagnosticList* diags = nullptr);
    Programme analyser();
    ExprPtr analyserExpressionUnique();

private:
    std::vector<Token> t_;
    std::string fichier_;
    DiagnosticList* diags_;
    size_t p_ = 0;

    const Token& c() const;
    const Token& peek(size_t offset) const;
    bool est(TokenKind k) const { return c().kind == k; }
    bool mot(const std::string& w) const { return c().kind == TokenKind::Ident && c().texte == w; }
    Token prend();
    bool accepte(TokenKind k);
    bool accepteMot(const std::string& w);
    Token exige(TokenKind k, const std::string& msg);
    void exigeMot(const std::string& w);
    void fins();
    void synchroniser();
    void erreur(const std::string& code, const std::string& msg, const SourceLoc& loc);

    TypeAnnotation parseType();
    std::vector<std::string> parseGeneriques();
    std::vector<ParamDecl> parseParams();
    std::vector<AppelArg> parseArgs();

    std::vector<StmtPtr> blocJusqua(const std::vector<std::string>& mots);
    StmtPtr instruction();
    StmtPtr parseVarDecl(bool estConstante);
    StmtPtr parseSi();
    StmtPtr parseRepeter();
    StmtPtr parseTantQue();
    StmtPtr parsePour();
    StmtPtr parseSelon();
    StmtPtr parseMacro();
    StmtPtr parseTester();
    StmtPtr parseVerifier();
    StmtPtr parseAvec();
    StmtPtr parseFonction(bool estPrive = false, bool estConstructeur = false, bool estAsynchrone = false);
    StmtPtr parseClasse();
    StmtPtr parseStructure();
    StmtPtr parseInterface();
    StmtPtr parseEnumeration();
    StmtPtr parseEssayer();
    StmtPtr parseImporter();
    StmtPtr parseDepuisImporter();

    ExprPtr expression();
    ExprPtr ternaire();
    ExprPtr logiqueOu();
    ExprPtr logiqueEt();
    ExprPtr logiqueNon();
    ExprPtr comparaison();
    ExprPtr coalesce();
    ExprPtr terme();
    ExprPtr facteur();
    ExprPtr unaire();
    ExprPtr puissance();
    ExprPtr postfixe();
    ExprPtr primaire();
    ExprPtr parseFTexte(const Token& tok);
    ExprPtr parseLambdaExpr(const SourceLoc& loc);
    bool looksLikeArrowLambda() const;
};

} // namespace hexal
