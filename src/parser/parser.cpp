#include "parser/parser.hpp"
#include "lexer/lexer.hpp"

#include <algorithm>

namespace hexal {

Parser::Parser(std::vector<Token> tokens, std::string fichier, DiagnosticList* diags)
    : t_(std::move(tokens)), fichier_(std::move(fichier)), diags_(diags) {
    if (t_.empty()) {
        Token eof;
        eof.kind = TokenKind::Fin;
        eof.loc = SourceLoc{fichier_, 1, 1, 1, 1};
        t_.push_back(eof);
    }
}

const Token& Parser::c() const {
    return t_[std::min(p_, t_.size() - 1)];
}

const Token& Parser::peek(size_t offset) const {
    return t_[std::min(p_ + offset, t_.size() - 1)];
}

Token Parser::prend() {
    Token tok = c();
    if (p_ + 1 < t_.size()) ++p_;
    return tok;
}

bool Parser::accepte(TokenKind k) {
    if (est(k)) { prend(); return true; }
    return false;
}

bool Parser::accepteMot(const std::string& w) {
    if (mot(w)) { prend(); return true; }
    return false;
}

void Parser::erreur(const std::string& code, const std::string& msg, const SourceLoc& loc) {
    if (diags_) {
        diags_->erreur(code, msg, loc);
        throw HexalError(code, msg, loc);
    }
    throw HexalError(code, msg, loc);
}

Token Parser::exige(TokenKind k, const std::string& msg) {
    if (!est(k)) {
        erreur("E2001", msg + " (trouvé '" + c().texte + "').", c().loc);
    }
    return prend();
}

void Parser::exigeMot(const std::string& w) {
    if (!accepteMot(w)) {
        erreur("E2002", "Le mot-clé '" + w + "' est attendu (trouvé '" + c().texte + "').", c().loc);
    }
}

void Parser::fins() {
    while (accepte(TokenKind::FinLigne)) {}
}

void Parser::synchroniser() {
    while (!est(TokenKind::Fin)) {
        if (accepte(TokenKind::FinLigne)) return;
        if (mot("variable") || mot("constante") || mot("fonction") || mot("classe") ||
            mot("structure") || mot("interface") || mot("enumeration") || mot("si") ||
            mot("tantque") || mot("pour") || mot("repeter") || mot("essayer") ||
            mot("importer") || mot("depuis") || mot("retourner") || mot("fin") ||
            mot("macro") || mot("tester") || mot("verifier") || mot("avec") || mot("selon")) {
            return;
        }
        prend();
    }
}

Programme Parser::analyser() {
    Programme prog;
    prog.fichier = fichier_;
    fins();
    while (!est(TokenKind::Fin)) {
        try {
            auto st = instruction();
            if (st) prog.instructions.push_back(std::move(st));
        } catch (const HexalError&) {
            if (!diags_) throw;
            synchroniser();
        }
        fins();
    }
    return prog;
}

ExprPtr Parser::analyserExpressionUnique() {
    fins();
    return expression();
}

TypeAnnotation Parser::parseType() {
    TypeAnnotation ta;
    Token tok = exige(TokenKind::Ident, "Nom de type attendu");
    ta.nom = tok.texte;
    ta.loc = tok.loc;
    if (accepte(TokenKind::Inferieur)) {
        if (!est(TokenKind::Superieur)) {
            do {
                ta.argsGeneriques.push_back(parseType());
            } while (accepte(TokenKind::Virgule));
        }
        exige(TokenKind::Superieur, "'>' attendu pour fermer les arguments génériques");
    }
    if (accepte(TokenKind::Interrogation)) {
        ta.estOptionnel = true;
    }
    return ta;
}

std::vector<std::string> Parser::parseGeneriques() {
    std::vector<std::string> gens;
    if (accepte(TokenKind::Inferieur)) {
        if (!est(TokenKind::Superieur)) {
            do {
                gens.push_back(exige(TokenKind::Ident, "Nom de paramètre générique attendu").texte);
            } while (accepte(TokenKind::Virgule));
        }
        exige(TokenKind::Superieur, "'>' attendu après les paramètres génériques");
    }
    return gens;
}

std::vector<ParamDecl> Parser::parseParams() {
    std::vector<ParamDecl> params;
    exige(TokenKind::ParentheseG, "'(' attendu");
    if (!est(TokenKind::ParentheseD)) {
        do {
            ParamDecl pd;
            Token nt = exige(TokenKind::Ident, "Nom de paramètre attendu");
            pd.nom = nt.texte;
            pd.loc = nt.loc;
            if (accepte(TokenKind::DeuxPoints)) {
                pd.type = parseType();
            }
            if (accepte(TokenKind::Egal)) {
                pd.defaut = expression();
            }
            params.push_back(std::move(pd));
        } while (accepte(TokenKind::Virgule));
    }
    exige(TokenKind::ParentheseD, "')' attendu");
    return params;
}

std::vector<AppelArg> Parser::parseArgs() {
    std::vector<AppelArg> args;
    exige(TokenKind::ParentheseG, "'(' attendu");
    if (!est(TokenKind::ParentheseD)) {
        do {
            if (est(TokenKind::ParentheseD)) break; // allow trailing comma
            AppelArg a;
            a.loc = c().loc;
            // Named argument: ident = expr
            if (est(TokenKind::Ident) && peek(1).kind == TokenKind::Egal) {
                a.nom = prend().texte;
                prend(); // '='
                a.valeur = expression();
            } else {
                a.valeur = expression();
            }
            args.push_back(std::move(a));
        } while (accepte(TokenKind::Virgule));
    }
    exige(TokenKind::ParentheseD, "')' attendu");
    return args;
}

std::vector<StmtPtr> Parser::blocJusqua(const std::vector<std::string>& mots) {
    std::vector<StmtPtr> r;
    fins();
    while (!est(TokenKind::Fin)) {
        if (est(TokenKind::Ident) && std::find(mots.begin(), mots.end(), c().texte) != mots.end()) {
            break;
        }
        try {
            auto st = instruction();
            if (st) r.push_back(std::move(st));
        } catch (const HexalError&) {
            if (!diags_) throw;
            synchroniser();
            if (est(TokenKind::Ident) && std::find(mots.begin(), mots.end(), c().texte) != mots.end()) break;
        }
        fins();
    }
    return r;
}

static bool isAssignToken(TokenKind k, AssignOp& op) {
    switch (k) {
        case TokenKind::Egal: op = AssignOp::Egal; return true;
        case TokenKind::PlusEgal: op = AssignOp::PlusEgal; return true;
        case TokenKind::MoinsEgal: op = AssignOp::MoinsEgal; return true;
        case TokenKind::EtoileEgal: op = AssignOp::EtoileEgal; return true;
        case TokenKind::BarreEgal: op = AssignOp::BarreEgal; return true;
        case TokenKind::BarreBarreEgal: op = AssignOp::BarreBarreEgal; return true;
        case TokenKind::PourcentEgal: op = AssignOp::PourcentEgal; return true;
        case TokenKind::EtoileEtoileEgal: op = AssignOp::EtoileEtoileEgal; return true;
        default: return false;
    }
}

StmtPtr Parser::instruction() {
    SourceLoc startLoc = c().loc;
    if (accepteMot("variable")) return parseVarDecl(false);
    if (accepteMot("constante")) return parseVarDecl(true);
    if (accepteMot("affecter")) {
        auto st = std::make_shared<AssignStmt>();
        st->loc = startLoc;
        st->cible = postfixe();
        AssignOp op = AssignOp::Egal;
        if (!isAssignToken(c().kind, op)) erreur("E2003", "'=' attendu dans 'affecter'.", c().loc);
        prend();
        st->op = op;
        st->valeur = expression();
        return st;
    }
    if (accepteMot("si")) return parseSi();
    if (accepteMot("repeter")) return parseRepeter();
    if (accepteMot("tantque")) return parseTantQue();
    if (accepteMot("pour")) return parsePour();
    if (accepteMot("selon")) return parseSelon();
    if (mot("macro") && peek(1).kind == TokenKind::Ident) {
        prend();
        return parseMacro();
    }
    if (mot("tester") && peek(1).kind == TokenKind::Texte) {
        prend();
        return parseTester();
    }
    if (mot("verifier") && peek(1).kind != TokenKind::Egal && peek(1).kind != TokenKind::Point &&
        peek(1).kind != TokenKind::CrochetG) {
        // Distinguish `verifier cond` from a user function call `verifier(x)` only when not followed by standalone `(`
        // Note: `verifier (a + b) == 5` works too! So allow `verifier` as statement unless it's an assignment target.
        prend();
        return parseVerifier();
    }
    if (mot("avec") && peek(1).kind != TokenKind::Egal && peek(1).kind != TokenKind::ParentheseG && peek(1).kind != TokenKind::Point) {
        prend();
        return parseAvec();
    }
    if ((mot("asynchrone") || mot("async")) && peek(1).kind == TokenKind::Ident && peek(1).texte == "fonction") {
        prend();
        prend();
        return parseFonction(false, false, true);
    }
    if (accepteMot("fonction")) return parseFonction(false, false, false);
    if (accepteMot("classe")) return parseClasse();
    if (accepteMot("structure")) return parseStructure();
    if (mot("interface") && peek(1).kind == TokenKind::Ident) {
        prend();
        return parseInterface();
    }
    if (accepteMot("enumeration")) return parseEnumeration();
    if (accepteMot("type")) {
        auto st = std::make_shared<TypeAliasStmt>();
        st->loc = startLoc;
        st->nom = exige(TokenKind::Ident, "Nom d'alias de type attendu").texte;
        exige(TokenKind::Egal, "'=' attendu après le nom de l'alias");
        st->cible = parseType();
        return st;
    }
    if (accepteMot("essayer")) return parseEssayer();
    if (accepteMot("lever")) {
        auto st = std::make_shared<LeverStmt>();
        st->loc = startLoc;
        st->expression = expression();
        return st;
    }
    if (accepteMot("importer")) return parseImporter();
    if (accepteMot("depuis")) return parseDepuisImporter();
    if (accepteMot("retourner")) {
        auto st = std::make_shared<RetournerStmt>();
        st->loc = startLoc;
        if (!est(TokenKind::FinLigne) && !est(TokenKind::Fin) && !mot("fin") &&
            !mot("sinon") && !mot("sinonsi") && !mot("attraper") && !mot("enfin") && !mot("cas") && !mot("defaut") &&
            !mot("variable") && !mot("constante") && !mot("si") && !mot("tantque") && !mot("pour") &&
            !mot("repeter") && !mot("selon") && !mot("essayer") && !mot("lever") && !mot("arreter") && !mot("continuer")) {
            st->valeur = expression();
        }
        return st;
    }
    if (accepteMot("arreter")) {
        auto st = std::make_shared<ArreterStmt>();
        st->loc = startLoc;
        return st;
    }
    if (accepteMot("continuer")) {
        auto st = std::make_shared<ContinuerStmt>();
        st->loc = startLoc;
        return st;
    }

    // Expression or assignment (x = ..., a[i] += ..., obj.x = ...)
    ExprPtr lhs = expression();
    AssignOp op = AssignOp::Egal;
    if (isAssignToken(c().kind, op)) {
        prend();
        if (!std::dynamic_pointer_cast<IdentExpr>(lhs) &&
            !std::dynamic_pointer_cast<IndexExpr>(lhs) &&
            !std::dynamic_pointer_cast<MembreExpr>(lhs)) {
            erreur("E2004", "Cible d'affectation invalide.", lhs->loc);
        }
        auto st = std::make_shared<AssignStmt>();
        st->loc = startLoc;
        st->cible = lhs;
        st->op = op;
        st->valeur = expression();
        return st;
    }
    return std::make_shared<ExprStmt>(lhs);
}

StmtPtr Parser::parseVarDecl(bool estConstante) {
    auto st = std::make_shared<VarDeclStmt>();
    st->loc = c().loc;
    st->estConstante = estConstante;
    if (accepte(TokenKind::ParentheseG)) {
        do {
            st->destructuration.push_back(exige(TokenKind::Ident, "Nom de variable attendu dans la déstructuration").texte);
        } while (accepte(TokenKind::Virgule));
        exige(TokenKind::ParentheseD, "')' attendu après la déstructuration");
        exige(TokenKind::Egal, "'=' attendu après la déstructuration");
        st->valeur = expression();
        return st;
    }
    Token nt = exige(TokenKind::Ident, "Nom de variable attendu");
    st->nom = nt.texte;
    st->loc = nt.loc;
    if (accepte(TokenKind::DeuxPoints)) {
        st->type = parseType();
    }
    exige(TokenKind::Egal, "'=' attendu dans la déclaration de variable");
    st->valeur = expression();
    return st;
}

StmtPtr Parser::parseSi() {
    auto st = std::make_shared<SiStmt>();
    st->loc = c().loc;
    SiBranche first;
    first.loc = c().loc;
    first.condition = expression();
    exigeMot("alors");
    first.corps = blocJusqua({"sinon", "sinonsi", "fin"});
    st->branches.push_back(std::move(first));

    while (true) {
        if (accepteMot("sinonsi")) {
            SiBranche br;
            br.loc = c().loc;
            br.condition = expression();
            exigeMot("alors");
            br.corps = blocJusqua({"sinon", "sinonsi", "fin"});
            st->branches.push_back(std::move(br));
        } else if (accepteMot("sinon")) {
            if (accepteMot("si")) {
                SiBranche br;
                br.loc = c().loc;
                br.condition = expression();
                exigeMot("alors");
                br.corps = blocJusqua({"sinon", "sinonsi", "fin"});
                st->branches.push_back(std::move(br));
            } else {
                st->sinonCorps = blocJusqua({"fin"});
                break;
            }
        } else {
            break;
        }
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseRepeter() {
    auto st = std::make_shared<RepeterStmt>();
    st->loc = c().loc;
    st->fois = expression();
    exigeMot("fois");
    st->corps = blocJusqua({"fin"});
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseTantQue() {
    auto st = std::make_shared<TantQueStmt>();
    st->loc = c().loc;
    st->condition = expression();
    exigeMot("faire");
    st->corps = blocJusqua({"fin"});
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parsePour() {
    SourceLoc loc = c().loc;
    // Destructuring: pour (k, v) dans iterable faire ... fin
    if (accepte(TokenKind::ParentheseG)) {
        auto st = std::make_shared<PourDansStmt>();
        st->loc = loc;
        do {
            st->destructuration.push_back(exige(TokenKind::Ident, "Nom de variable attendu").texte);
        } while (accepte(TokenKind::Virgule));
        exige(TokenKind::ParentheseD, "')' attendu");
        exigeMot("dans");
        st->iterable = expression();
        exigeMot("faire");
        st->corps = blocJusqua({"fin"});
        exigeMot("fin");
        return st;
    }

    // Optional "chaque" syntactic sugar: `pour chaque x dans liste faire`
    accepteMot("chaque");
    Token varTok = exige(TokenKind::Ident, "Nom de variable de boucle attendu");

    if (accepteMot("dans")) {
        auto st = std::make_shared<PourDansStmt>();
        st->loc = loc;
        st->variable = varTok.texte;
        st->iterable = expression();
        exigeMot("faire");
        st->corps = blocJusqua({"fin"});
        exigeMot("fin");
        return st;
    }
    if (accepteMot("de")) {
        auto st = std::make_shared<PourCompteurStmt>();
        st->loc = loc;
        st->variable = varTok.texte;
        st->debut = expression();
        if (!accepteMot("a") && !accepteMot("à")) {
            erreur("E2005", "Le mot-clé 'a' (ou 'à') est attendu dans la boucle 'pour'.", c().loc);
        }
        st->fin = expression();
        if (accepteMot("pas")) {
            st->pas = expression();
        }
        exigeMot("faire");
        st->corps = blocJusqua({"fin"});
        exigeMot("fin");
        return st;
    }
    erreur("E2006", "'dans' ou 'de' attendu après la variable de boucle 'pour'.", c().loc);
    return nullptr;
}

StmtPtr Parser::parseSelon() {
    auto st = std::make_shared<SelonStmt>();
    st->loc = c().loc;
    st->sujet = expression();
    fins();
    while (!est(TokenKind::Fin) && !mot("fin")) {
        if (accepteMot("cas")) {
            SelonCas sc;
            sc.loc = c().loc;
            do {
                CasPattern pat;
                pat.loc = c().loc;
                if (mot("_")) {
                    prend();
                    pat.kind = CasPatternKind::Joker;
                } else if (est(TokenKind::ParentheseG) && peek(1).kind == TokenKind::Ident &&
                           (peek(2).kind == TokenKind::Virgule || peek(2).kind == TokenKind::ParentheseD)) {
                    // Tuple destructuring pattern: `cas (a, b)`
                    size_t look = 1;
                    bool allIdents = true;
                    int count = 0;
                    while (peek(look).kind != TokenKind::ParentheseD && peek(look).kind != TokenKind::Fin) {
                        if (peek(look).kind != TokenKind::Ident) { allIdents = false; break; }
                        ++count;
                        ++look;
                        if (peek(look).kind == TokenKind::Virgule) ++look;
                        else if (peek(look).kind != TokenKind::ParentheseD) { allIdents = false; break; }
                    }
                    if (allIdents && count >= 2 && peek(look).kind == TokenKind::ParentheseD) {
                        prend(); // '('
                        pat.kind = CasPatternKind::Tuple;
                        pat.aParentheses = true;
                        do {
                            if (est(TokenKind::ParentheseD)) break;
                            pat.bindings.push_back(exige(TokenKind::Ident, "Nom de variable attendu dans le motif tuple").texte);
                        } while (accepte(TokenKind::Virgule));
                        exige(TokenKind::ParentheseD, "')' attendu dans le motif tuple");
                    } else {
                        pat.kind = CasPatternKind::Valeur;
                        pat.expr = expression();
                        sc.motifs.push_back(pat.expr);
                    }
                } else if (est(TokenKind::Ident) &&
                           (peek(1).kind == TokenKind::ParentheseG ||
                            (peek(1).kind == TokenKind::Point && peek(2).kind == TokenKind::Ident && peek(3).kind == TokenKind::ParentheseG))) {
                    // Variant destructuring pattern: `cas Succes(v)` or `cas Forme.Cercle(r)`
                    std::string first = prend().texte;
                    if (accepte(TokenKind::Point)) {
                        pat.enumNom = first;
                        pat.varianteNom = exige(TokenKind::Ident, "Nom de variante attendu après '.'").texte;
                    } else {
                        pat.varianteNom = first;
                    }
                    pat.kind = CasPatternKind::Variante;
                    pat.aParentheses = true;
                    exige(TokenKind::ParentheseG, "'(' attendu");
                    if (!est(TokenKind::ParentheseD)) {
                        do {
                            if (est(TokenKind::ParentheseD)) break;
                            pat.bindings.push_back(exige(TokenKind::Ident, "Nom de variable attendu dans le motif de variante").texte);
                        } while (accepte(TokenKind::Virgule));
                    }
                    exige(TokenKind::ParentheseD, "')' attendu après le motif de variante");
                } else if (est(TokenKind::Ident) &&
                           (c().texte == "Aucun" || c().texte == "Succes" || c().texte == "Echec") &&
                           peek(1).kind != TokenKind::Point && peek(1).kind != TokenKind::Plus &&
                           peek(1).kind != TokenKind::Moins) {
                    pat.kind = CasPatternKind::Variante;
                    pat.varianteNom = prend().texte;
                    pat.aParentheses = false;
                } else if (est(TokenKind::Ident) && peek(1).kind == TokenKind::Point && peek(2).kind == TokenKind::Ident &&
                           (peek(3).kind == TokenKind::FinLigne || peek(3).kind == TokenKind::Virgule ||
                            peek(3).kind == TokenKind::DeuxPoints ||
                            (peek(3).kind == TokenKind::Ident && (peek(3).texte == "alors" || peek(3).texte == "si")))) {
                    // Qualified unit variant or constant: keep expression for runtime equality + store variant info for exhaustiveness
                    ExprPtr ex = expression();
                    if (auto mem = std::dynamic_pointer_cast<MembreExpr>(ex)) {
                        if (auto id = std::dynamic_pointer_cast<IdentExpr>(mem->objet)) {
                            pat.enumNom = id->nom;
                            pat.varianteNom = mem->membre;
                        }
                    }
                    pat.kind = CasPatternKind::Valeur;
                    pat.expr = ex;
                    sc.motifs.push_back(ex);
                } else {
                    pat.kind = CasPatternKind::Valeur;
                    pat.expr = expression();
                    sc.motifs.push_back(pat.expr);
                }
                sc.motifsAvances.push_back(std::move(pat));
            } while (accepte(TokenKind::Virgule));

            // Optional guard clause: `cas Succes(x) si x > 0 alors`
            if (accepteMot("si")) {
                sc.garde = expression();
            }
            accepteMot("alors");
            accepte(TokenKind::DeuxPoints);
            sc.corps = blocJusqua({"cas", "defaut", "défaut", "sinon", "fin"});
            st->cas.push_back(std::move(sc));
        } else if (accepteMot("defaut") || accepteMot("défaut") || accepteMot("sinon")) {
            accepteMot("alors");
            accepte(TokenKind::DeuxPoints);
            st->defautCorps = blocJusqua({"fin"});
            break;
        } else {
            erreur("E2007", "'cas', 'sinon', 'defaut' ou 'fin' attendu dans 'selon'.", c().loc);
        }
        fins();
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseMacro() {
    auto st = std::make_shared<MacroDeclStmt>();
    Token nt = exige(TokenKind::Ident, "Nom de macro attendu");
    st->nom = nt.texte;
    st->loc = nt.loc;
    exige(TokenKind::ParentheseG, "'(' attendu après le nom de la macro");
    if (!est(TokenKind::ParentheseD)) {
        do {
            if (est(TokenKind::ParentheseD)) break;
            st->params.push_back(exige(TokenKind::Ident, "Nom de paramètre de macro attendu").texte);
        } while (accepte(TokenKind::Virgule));
    }
    exige(TokenKind::ParentheseD, "')' attendu après les paramètres de la macro");
    if (accepte(TokenKind::FlecheDouble)) {
        st->exprCorps = expression();
    } else {
        st->blocCorps = blocJusqua({"fin"});
        exigeMot("fin");
    }
    return st;
}

StmtPtr Parser::parseTester() {
    auto st = std::make_shared<TesterStmt>();
    Token nameTok = exige(TokenKind::Texte, "Nom de test (chaîne de caractères) attendu après 'tester'");
    st->nom = nameTok.texte;
    st->loc = nameTok.loc;
    st->corps = blocJusqua({"fin"});
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseVerifier() {
    auto st = std::make_shared<VerifierStmt>();
    st->loc = c().loc;
    st->condition = expression();
    if (accepte(TokenKind::Virgule)) {
        st->message = expression();
    }
    return st;
}

StmtPtr Parser::parseAvec() {
    auto st = std::make_shared<AvecStmt>();
    st->loc = c().loc;
    st->ressource = expression();
    exigeMot("comme");
    st->variable = exige(TokenKind::Ident, "Nom de variable attendu après 'comme' dans 'avec'").texte;
    accepteMot("faire");
    st->corps = blocJusqua({"fin"});
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseFonction(bool estPrive, bool estConstructeur, bool estAsynchrone) {
    auto st = std::make_shared<FonctionStmt>();
    st->estPrive = estPrive;
    st->estConstructeur = estConstructeur;
    st->estAsynchrone = estAsynchrone;
    if (estConstructeur) {
        st->nom = "constructeur";
        st->loc = c().loc;
    } else {
        Token nt = exige(TokenKind::Ident, "Nom de fonction attendu");
        st->nom = nt.texte;
        st->loc = nt.loc;
        st->paramsGeneriques = parseGeneriques();
    }
    st->params = parseParams();
    if (accepte(TokenKind::Fleche)) {
        st->typeRetour = parseType();
    }
    st->corps = blocJusqua({"fin"});
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseClasse() {
    auto st = std::make_shared<ClasseStmt>();
    Token nt = exige(TokenKind::Ident, "Nom de classe attendu");
    st->nom = nt.texte;
    st->loc = nt.loc;
    st->paramsGeneriques = parseGeneriques();

    if (accepteMot("herite")) {
        st->parent = exige(TokenKind::Ident, "Nom de classe parente attendu").texte;
    }
    if (accepteMot("implemente")) {
        do {
            st->interfaces.push_back(exige(TokenKind::Ident, "Nom d'interface attendu").texte);
        } while (accepte(TokenKind::Virgule));
    }
    fins();
    while (!est(TokenKind::Fin) && !mot("fin")) {
        bool isPriv = false;
        if (accepteMot("prive")) isPriv = true;
        else accepteMot("public");

        if (accepteMot("constructeur")) {
            st->constructeur = std::static_pointer_cast<FonctionStmt>(parseFonction(isPriv, true, false));
        } else if ((mot("asynchrone") || mot("async")) && peek(1).kind == TokenKind::Ident && peek(1).texte == "fonction") {
            prend(); prend();
            st->methodes.push_back(std::static_pointer_cast<FonctionStmt>(parseFonction(isPriv, false, true)));
        } else if (accepteMot("fonction")) {
            st->methodes.push_back(std::static_pointer_cast<FonctionStmt>(parseFonction(isPriv, false, false)));
        } else {
            // Field declaration: [variable|attribut] nom[: Type] [= expr]
            if ((mot("variable") || mot("attribut")) && peek(1).kind == TokenKind::Ident) {
                prend();
            }
            ChampDecl ch;
            Token ft = exige(TokenKind::Ident, "Nom d'attribut ou déclaration de méthode attendu");
            ch.nom = ft.texte;
            ch.loc = ft.loc;
            ch.estPrive = isPriv;
            if (accepte(TokenKind::DeuxPoints)) ch.type = parseType();
            if (accepte(TokenKind::Egal)) ch.defaut = expression();
            st->champs.push_back(std::move(ch));
        }
        fins();
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseStructure() {
    auto st = std::make_shared<StructureStmt>();
    Token nt = exige(TokenKind::Ident, "Nom de structure attendu");
    st->nom = nt.texte;
    st->loc = nt.loc;
    st->paramsGeneriques = parseGeneriques();
    fins();
    while (!est(TokenKind::Fin) && !mot("fin")) {
        bool isPriv = false;
        if (accepteMot("prive")) isPriv = true;
        else accepteMot("public");

        if ((mot("asynchrone") || mot("async")) && peek(1).kind == TokenKind::Ident && peek(1).texte == "fonction") {
            prend(); prend();
            st->methodes.push_back(std::static_pointer_cast<FonctionStmt>(parseFonction(isPriv, false, true)));
        } else if (accepteMot("fonction")) {
            st->methodes.push_back(std::static_pointer_cast<FonctionStmt>(parseFonction(isPriv, false, false)));
        } else {
            if ((mot("variable") || mot("attribut")) && peek(1).kind == TokenKind::Ident) {
                prend();
            }
            accepteMot("variable");
            ChampDecl ch;
            Token ft = exige(TokenKind::Ident, "Nom de champ attendu");
            ch.nom = ft.texte;
            ch.loc = ft.loc;
            ch.estPrive = isPriv;
            if (accepte(TokenKind::DeuxPoints)) ch.type = parseType();
            if (accepte(TokenKind::Egal)) ch.defaut = expression();
            st->champs.push_back(std::move(ch));
        }
        fins();
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseInterface() {
    auto st = std::make_shared<InterfaceStmt>();
    Token nt = exige(TokenKind::Ident, "Nom d'interface attendu");
    st->nom = nt.texte;
    st->loc = nt.loc;
    fins();
    while (!est(TokenKind::Fin) && !mot("fin")) {
        exigeMot("fonction");
        InterfaceMethodeSig sig;
        Token mt = exige(TokenKind::Ident, "Nom de méthode d'interface attendu");
        sig.nom = mt.texte;
        sig.loc = mt.loc;
        sig.params = parseParams();
        if (accepte(TokenKind::Fleche)) sig.typeRetour = parseType();
        st->methodes.push_back(std::move(sig));
        fins();
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseEnumeration() {
    auto st = std::make_shared<EnumerationStmt>();
    Token nt = exige(TokenKind::Ident, "Nom d'énumération attendu");
    st->nom = nt.texte;
    st->loc = nt.loc;
    fins();
    while (!est(TokenKind::Fin) && !mot("fin")) {
        VarianteEnum v;
        Token vt = exige(TokenKind::Ident, "Nom de variante d'énumération attendu");
        v.nom = vt.texte;
        v.loc = vt.loc;
        if (est(TokenKind::ParentheseG)) {
            v.champs = parseParams();
        }
        st->variantes.push_back(std::move(v));
        accepte(TokenKind::Virgule);
        fins();
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseEssayer() {
    auto st = std::make_shared<EssayerStmt>();
    st->loc = c().loc;
    st->corps = blocJusqua({"attraper", "enfin", "fin"});
    while (accepteMot("attraper")) {
        AttraperClause cl;
        cl.loc = c().loc;
        if (est(TokenKind::Ident) && !mot("fin") && !mot("enfin")) {
            cl.variable = prend().texte;
            if (accepte(TokenKind::DeuxPoints)) {
                cl.typeErreur = exige(TokenKind::Ident, "Nom de type d'erreur attendu").texte;
            }
        }
        cl.corps = blocJusqua({"attraper", "enfin", "fin"});
        st->attrapers.push_back(std::move(cl));
    }
    if (accepteMot("enfin")) {
        st->enfinCorps = blocJusqua({"fin"});
    }
    exigeMot("fin");
    return st;
}

StmtPtr Parser::parseImporter() {
    auto st = std::make_shared<ImporterStmt>();
    st->loc = c().loc;
    st->estDepuis = false;
    if (est(TokenKind::Texte)) {
        st->module = prend().texte;
    } else {
        st->module = exige(TokenKind::Ident, "Nom de module attendu").texte;
        while (accepte(TokenKind::Point)) {
            st->module += "." + exige(TokenKind::Ident, "Segment de module attendu").texte;
        }
    }
    if (accepteMot("comme")) {
        st->alias = exige(TokenKind::Ident, "Nom d'alias attendu après 'comme'").texte;
    }
    return st;
}

StmtPtr Parser::parseDepuisImporter() {
    auto st = std::make_shared<ImporterStmt>();
    st->loc = c().loc;
    st->estDepuis = true;
    if (est(TokenKind::Texte)) {
        st->module = prend().texte;
    } else {
        st->module = exige(TokenKind::Ident, "Nom de module attendu après 'depuis'").texte;
        while (accepte(TokenKind::Point)) {
            st->module += "." + exige(TokenKind::Ident, "Segment de module attendu").texte;
        }
    }
    exigeMot("importer");
    do {
        ImportSymbole sym;
        Token t = exige(TokenKind::Ident, "Nom de symbole à importer attendu");
        sym.nom = t.texte;
        sym.loc = t.loc;
        if (accepteMot("comme")) {
            sym.alias = exige(TokenKind::Ident, "Nom d'alias attendu").texte;
        }
        st->symboles.push_back(std::move(sym));
    } while (accepte(TokenKind::Virgule));
    return st;
}

// ============================================================================
// Expressions
// ============================================================================

ExprPtr Parser::expression() {
    return ternaire();
}

ExprPtr Parser::ternaire() {
    ExprPtr e = logiqueOu();
    if (mot("si")) {
        // Disambiguate ternary (`a si cond sinon b`) from a following `si cond alors` statement inside (...) lambdas
        bool isTernary = false;
        int depth = 0;
        for (size_t i = p_ + 1; i < t_.size(); ++i) {
            const Token& tk = t_[i];
            if (tk.kind == TokenKind::Fin || tk.kind == TokenKind::FinLigne) break;
            if (tk.kind == TokenKind::ParentheseG || tk.kind == TokenKind::CrochetG || tk.kind == TokenKind::AccoladeG) {
                ++depth;
            } else if (tk.kind == TokenKind::ParentheseD || tk.kind == TokenKind::CrochetD || tk.kind == TokenKind::AccoladeD) {
                if (depth == 0) break;
                --depth;
            } else if (depth == 0 && tk.kind == TokenKind::Ident) {
                if (tk.texte == "alors" || tk.texte == "fin") { isTernary = false; break; }
                if (tk.texte == "sinon") { isTernary = true; break; }
            }
        }
        if (isTernary) {
            SourceLoc loc = c().loc;
            prend(); // 'si'
            ExprPtr cond = logiqueOu();
            exigeMot("sinon");
            ExprPtr faux = ternaire();
            return std::make_shared<TernaireExpr>(cond, e, faux, loc);
        }
    }
    return e;
}

ExprPtr Parser::logiqueOu() {
    ExprPtr e = logiqueEt();
    while (accepteMot("ou")) {
        SourceLoc loc = c().loc;
        e = std::make_shared<BinExpr>(e, BinaryOp::Ou, logiqueEt(), loc);
    }
    return e;
}

ExprPtr Parser::logiqueEt() {
    ExprPtr e = logiqueNon();
    while (accepteMot("et")) {
        SourceLoc loc = c().loc;
        e = std::make_shared<BinExpr>(e, BinaryOp::Et, logiqueNon(), loc);
    }
    return e;
}

ExprPtr Parser::logiqueNon() {
    if (accepteMot("non") || accepte(TokenKind::Non)) {
        SourceLoc loc = c().loc;
        return std::make_shared<UnaExpr>(UnaryOp::Non, logiqueNon(), loc);
    }
    return comparaison();
}

ExprPtr Parser::comparaison() {
    ExprPtr e = coalesce();
    while (true) {
        SourceLoc loc = c().loc;
        if (accepte(TokenKind::EgalEgal)) e = std::make_shared<BinExpr>(e, BinaryOp::Eq, coalesce(), loc);
        else if (accepte(TokenKind::Different)) e = std::make_shared<BinExpr>(e, BinaryOp::Neq, coalesce(), loc);
        else if (accepte(TokenKind::Inferieur)) e = std::make_shared<BinExpr>(e, BinaryOp::Lt, coalesce(), loc);
        else if (accepte(TokenKind::InferieurEgal)) e = std::make_shared<BinExpr>(e, BinaryOp::Le, coalesce(), loc);
        else if (accepte(TokenKind::Superieur)) e = std::make_shared<BinExpr>(e, BinaryOp::Gt, coalesce(), loc);
        else if (accepte(TokenKind::SuperieurEgal)) e = std::make_shared<BinExpr>(e, BinaryOp::Ge, coalesce(), loc);
        else if (accepteMot("dans")) e = std::make_shared<BinExpr>(e, BinaryOp::Dans, coalesce(), loc);
        else if (mot("pas") && peek(1).kind == TokenKind::Ident && peek(1).texte == "dans") {
            prend(); prend();
            e = std::make_shared<BinExpr>(e, BinaryOp::PasDans, coalesce(), loc);
        } else break;
    }
    return e;
}

ExprPtr Parser::coalesce() {
    ExprPtr e = terme();
    while (accepte(TokenKind::DoubleInterro)) {
        SourceLoc loc = c().loc;
        e = std::make_shared<BinExpr>(e, BinaryOp::Coalesce, terme(), loc);
    }
    return e;
}

ExprPtr Parser::terme() {
    ExprPtr e = facteur();
    while (est(TokenKind::Plus) || est(TokenKind::Moins)) {
        Token op = prend();
        e = std::make_shared<BinExpr>(e, op.kind == TokenKind::Plus ? BinaryOp::Add : BinaryOp::Sub, facteur(), op.loc);
    }
    return e;
}

ExprPtr Parser::facteur() {
    ExprPtr e = unaire();
    while (est(TokenKind::Etoile) || est(TokenKind::Barre) || est(TokenKind::BarreBarre) || est(TokenKind::Pourcent)) {
        Token op = prend();
        BinaryOp bop = BinaryOp::Mul;
        if (op.kind == TokenKind::Barre) bop = BinaryOp::Div;
        else if (op.kind == TokenKind::BarreBarre) bop = BinaryOp::FloorDiv;
        else if (op.kind == TokenKind::Pourcent) bop = BinaryOp::Mod;
        e = std::make_shared<BinExpr>(e, bop, unaire(), op.loc);
    }
    return e;
}

ExprPtr Parser::unaire() {
    if (est(TokenKind::Moins) || est(TokenKind::Plus)) {
        Token op = prend();
        return std::make_shared<UnaExpr>(op.kind == TokenKind::Moins ? UnaryOp::Neg : UnaryOp::Plus, unaire(), op.loc);
    }
    if (mot("attendre") || mot("await")) {
        TokenKind nk = peek(1).kind;
        if (nk != TokenKind::ParentheseG && nk != TokenKind::Point && nk != TokenKind::Egal &&
            nk != TokenKind::Virgule && nk != TokenKind::ParentheseD && nk != TokenKind::CrochetD &&
            nk != TokenKind::AccoladeD && nk != TokenKind::FinLigne && nk != TokenKind::Fin) {
            SourceLoc loc = prend().loc;
            return std::make_shared<AttendreExpr>(unaire(), loc);
        }
    }
    return puissance();
}

ExprPtr Parser::puissance() {
    ExprPtr e = postfixe();
    if (accepte(TokenKind::EtoileEtoile)) {
        SourceLoc loc = c().loc;
        // Right-associative: 2 ** 3 ** 2 == 2 ** (3 ** 2)
        return std::make_shared<BinExpr>(e, BinaryOp::Pow, unaire(), loc);
    }
    return e;
}

ExprPtr Parser::postfixe() {
    ExprPtr e = primaire();
    while (true) {
        if (est(TokenKind::ParentheseG)) {
            SourceLoc loc = c().loc;
            auto args = parseArgs();
            e = std::make_shared<AppelExpr>(e, std::move(args), loc);
        } else if (accepte(TokenKind::Point)) {
            Token m = exige(TokenKind::Ident, "Nom d'attribut ou de méthode attendu après '.'");
            e = std::make_shared<MembreExpr>(e, m.texte, m.loc);
        } else if (accepte(TokenKind::CrochetG)) {
            SourceLoc loc = c().loc;
            ExprPtr first, second, third;
            bool isSlice = false;
            if (!est(TokenKind::DeuxPoints) && !est(TokenKind::CrochetD)) {
                first = expression();
            }
            if (accepte(TokenKind::DeuxPoints)) {
                isSlice = true;
                if (!est(TokenKind::DeuxPoints) && !est(TokenKind::CrochetD)) {
                    second = expression();
                }
                if (accepte(TokenKind::DeuxPoints)) {
                    if (!est(TokenKind::CrochetD)) {
                        third = expression();
                    }
                }
            }
            exige(TokenKind::CrochetD, "']' attendu");
            if (isSlice) e = std::make_shared<SliceExpr>(e, first, second, third, loc);
            else {
                if (!first) erreur("E2008", "Indice attendu entre '[' et ']'.", loc);
                e = std::make_shared<IndexExpr>(e, first, loc);
            }
        } else {
            break;
        }
    }
    return e;
}

bool Parser::looksLikeArrowLambda() const {
    if (!est(TokenKind::ParentheseG)) return false;
    int depth = 0;
    for (size_t i = p_; i < t_.size(); ++i) {
        if (t_[i].kind == TokenKind::ParentheseG) ++depth;
        else if (t_[i].kind == TokenKind::ParentheseD) {
            --depth;
            if (depth == 0) {
                return (i + 1 < t_.size() && t_[i + 1].kind == TokenKind::FlecheDouble);
            }
        }
    }
    return false;
}

ExprPtr Parser::parseLambdaExpr(const SourceLoc& loc) {
    auto lam = std::make_shared<LambdaExpr>(loc);
    lam->params = parseParams();
    if (accepte(TokenKind::Fleche)) {
        lam->typeRetour = parseType();
    }
    if (accepte(TokenKind::FlecheDouble)) {
        lam->exprCorps = expression();
    } else {
        lam->blocCorps = blocJusqua({"fin"});
        exigeMot("fin");
    }
    return lam;
}

ExprPtr Parser::parseFTexte(const Token& tok) {
    const std::string& raw = tok.texte;
    std::vector<ExprPtr> parts;
    std::string lit;
    size_t i = 0;
    while (i < raw.size()) {
        if (raw[i] == '{') {
            if (i + 1 < raw.size() && raw[i + 1] == '{') {
                lit.push_back('{');
                i += 2;
                continue;
            }
            if (!lit.empty()) {
                parts.push_back(std::make_shared<LitTexteExpr>(lit, tok.loc));
                lit.clear();
            }
            ++i;
            int depth = 1;
            size_t exprStart = i;
            bool inStr = false;
            char strDelim = 0;
            while (i < raw.size() && depth > 0) {
                char ch = raw[i];
                if (inStr) {
                    if (ch == '\\' && i + 1 < raw.size()) { i += 2; continue; }
                    if (ch == strDelim) inStr = false;
                } else {
                    if (ch == '"' || ch == '\'') { inStr = true; strDelim = ch; }
                    else if (ch == '{') ++depth;
                    else if (ch == '}') --depth;
                }
                if (depth > 0) ++i;
            }
            if (depth != 0) {
                erreur("E2009", "Accolade '{' non fermée dans le texte formaté.", tok.loc);
            }
            std::string exprSrc = raw.substr(exprStart, i - exprStart);
            ++i; // consume '}'
            Lexer subLex(exprSrc, fichier_);
            auto subToks = subLex.analyser(diags_);
            Parser subParser(std::move(subToks), fichier_, diags_);
            parts.push_back(subParser.analyserExpressionUnique());
        } else if (raw[i] == '}' && i + 1 < raw.size() && raw[i + 1] == '}') {
            lit.push_back('}');
            i += 2;
        } else {
            lit.push_back(raw[i++]);
        }
    }
    if (!lit.empty() || parts.empty()) {
        parts.push_back(std::make_shared<LitTexteExpr>(lit, tok.loc));
    }
    return std::make_shared<FTexteExpr>(std::move(parts), tok.loc);
}

ExprPtr Parser::primaire() {
    SourceLoc loc = c().loc;
    if (est(TokenKind::Entier)) {
        Token t = prend();
        return std::make_shared<LitEntierExpr>(t.valEntier, t.loc);
    }
    if (est(TokenKind::Decimal)) {
        Token t = prend();
        return std::make_shared<LitDecimalExpr>(t.valDecimal, t.loc);
    }
    if (est(TokenKind::Texte)) {
        Token t = prend();
        return std::make_shared<LitTexteExpr>(t.texte, t.loc);
    }
    if (est(TokenKind::FTexte)) {
        Token t = prend();
        return parseFTexte(t);
    }

    // Arrow lambda: (x, y) => expr
    if (looksLikeArrowLambda()) {
        return parseLambdaExpr(loc);
    }

    // Parenthesized expression or tuple: (), (a,), (a, b)
    if (accepte(TokenKind::ParentheseG)) {
        if (accepte(TokenKind::ParentheseD)) {
            return std::make_shared<TupleExpr>(std::vector<ExprPtr>{}, loc);
        }
        ExprPtr first = expression();
        if (accepte(TokenKind::Virgule)) {
            std::vector<ExprPtr> elems = {first};
            if (!est(TokenKind::ParentheseD)) {
                do {
                    if (est(TokenKind::ParentheseD)) break;
                    elems.push_back(expression());
                } while (accepte(TokenKind::Virgule));
            }
            exige(TokenKind::ParentheseD, "')' attendu");
            return std::make_shared<TupleExpr>(std::move(elems), loc);
        }
        exige(TokenKind::ParentheseD, "')' attendu");
        return first;
    }

    // List literal: [e1, e2, ...]
    if (accepte(TokenKind::CrochetG)) {
        std::vector<ExprPtr> elems;
        if (!est(TokenKind::CrochetD)) {
            do {
                if (est(TokenKind::CrochetD)) break;
                elems.push_back(expression());
            } while (accepte(TokenKind::Virgule));
        }
        exige(TokenKind::CrochetD, "']' attendu");
        return std::make_shared<ListeExpr>(std::move(elems), loc);
    }

    // Dict literal: {k: v, ...}
    if (accepte(TokenKind::AccoladeG)) {
        std::vector<std::pair<ExprPtr, ExprPtr>> paires;
        if (!est(TokenKind::AccoladeD)) {
            do {
                if (est(TokenKind::AccoladeD)) break;
                ExprPtr k = expression();
                exige(TokenKind::DeuxPoints, "':' attendu dans le dictionnaire");
                ExprPtr v = expression();
                paires.emplace_back(k, v);
            } while (accepte(TokenKind::Virgule));
        }
        exige(TokenKind::AccoladeD, "'}' attendu");
        return std::make_shared<DicoExpr>(std::move(paires), loc);
    }

    // Set literal: #{e1, e2, ...}
    if (accepte(TokenKind::EnsembleOuvr)) {
        std::vector<ExprPtr> elems;
        if (!est(TokenKind::AccoladeD)) {
            do {
                if (est(TokenKind::AccoladeD)) break;
                elems.push_back(expression());
            } while (accepte(TokenKind::Virgule));
        }
        exige(TokenKind::AccoladeD, "'}' attendu pour fermer l'ensemble");
        return std::make_shared<EnsembleExpr>(std::move(elems), loc);
    }

    // Anonymous function expression: `fonction(x) => x * 2` or `fonction(x) ... fin`
    if (accepteMot("fonction")) {
        return parseLambdaExpr(loc);
    }

    // super(...) or super.methode(...)
    if (accepteMot("super")) {
        if (accepte(TokenKind::Point)) {
            std::string m = exige(TokenKind::Ident, "Nom de méthode attendu après 'super.'").texte;
            auto args = parseArgs();
            return std::make_shared<SuperExpr>(m, std::move(args), loc);
        }
        auto args = parseArgs();
        return std::make_shared<SuperExpr>("constructeur", std::move(args), loc);
    }

    if (est(TokenKind::Ident)) {
        Token t = prend();
        if (t.texte == "vrai") return std::make_shared<LitBoolExpr>(true, t.loc);
        if (t.texte == "faux") return std::make_shared<LitBoolExpr>(false, t.loc);
        if (t.texte == "nul") return std::make_shared<LitNulExpr>(t.loc);
        return std::make_shared<IdentExpr>(t.texte, t.loc);
    }

    erreur("E2010", "Expression attendue (trouvé '" + c().texte + "').", c().loc);
    return nullptr;
}

} // namespace hexal
