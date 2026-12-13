#include "lexer/lexer.hpp"
#include "common/utf8.hpp"

#include <cctype>
#include <cstdlib>

namespace hexal {

const char* tokenKindName(TokenKind k) {
    switch (k) {
        case TokenKind::Fin: return "fin de fichier";
        case TokenKind::FinLigne: return "fin de ligne";
        case TokenKind::Entier: return "entier";
        case TokenKind::Decimal: return "decimal";
        case TokenKind::Texte: return "texte";
        case TokenKind::FTexte: return "texte formaté";
        case TokenKind::Ident: return "identifiant";
        case TokenKind::Plus: return "+";
        case TokenKind::Moins: return "-";
        case TokenKind::Etoile: return "*";
        case TokenKind::EtoileEtoile: return "**";
        case TokenKind::Barre: return "/";
        case TokenKind::BarreBarre: return "//";
        case TokenKind::Pourcent: return "%";
        case TokenKind::Egal: return "=";
        case TokenKind::PlusEgal: return "+=";
        case TokenKind::MoinsEgal: return "-=";
        case TokenKind::EtoileEgal: return "*=";
        case TokenKind::BarreEgal: return "/=";
        case TokenKind::BarreBarreEgal: return "//=";
        case TokenKind::PourcentEgal: return "%=";
        case TokenKind::EtoileEtoileEgal: return "**=";
        case TokenKind::EgalEgal: return "==";
        case TokenKind::Different: return "!=";
        case TokenKind::Inferieur: return "<";
        case TokenKind::InferieurEgal: return "<=";
        case TokenKind::Superieur: return ">";
        case TokenKind::SuperieurEgal: return ">=";
        case TokenKind::Non: return "!";
        case TokenKind::Interrogation: return "?";
        case TokenKind::DoubleInterro: return "??";
        case TokenKind::ParentheseG: return "(";
        case TokenKind::ParentheseD: return ")";
        case TokenKind::CrochetG: return "[";
        case TokenKind::CrochetD: return "]";
        case TokenKind::AccoladeG: return "{";
        case TokenKind::AccoladeD: return "}";
        case TokenKind::EnsembleOuvr: return "#{";
        case TokenKind::Virgule: return ",";
        case TokenKind::DeuxPoints: return ":";
        case TokenKind::Point: return ".";
        case TokenKind::Fleche: return "->";
        case TokenKind::FlecheDouble: return "=>";
    }
    return "?";
}

Lexer::Lexer(std::string source, std::string fichier)
    : s_(std::move(source)), fichier_(std::move(fichier)) {
    // Strip UTF-8 BOM if present
    if (s_.size() >= 3 && static_cast<unsigned char>(s_[0]) == 0xEF &&
        static_cast<unsigned char>(s_[1]) == 0xBB && static_cast<unsigned char>(s_[2]) == 0xBF) {
        s_.erase(0, 3);
    }
}

char Lexer::avance() {
    if (p_ >= s_.size()) return '\0';
    char c = s_[p_++];
    if (c == '\n') {
        ++ligne_;
        col_ = 1;
    } else if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
        // Count UTF-8 code points for accurate column numbers
        ++col_;
    }
    return c;
}

bool Lexer::estDebutIdent(unsigned char c) const {
    return std::isalpha(c) || c == '_' || c >= 128;
}

bool Lexer::estSuiteIdent(unsigned char c) const {
    return std::isalnum(c) || c == '_' || c >= 128;
}

std::string Lexer::lireChaine(char delim, bool triple, int startLine, int startCol, DiagnosticList* diags) {
    std::string out;
    bool closed = false;
    while (p_ < s_.size()) {
        if (triple) {
            if (courant() == delim && suivant(1) == delim && suivant(2) == delim) {
                avance(); avance(); avance();
                closed = true;
                break;
            }
        } else {
            if (courant() == delim) {
                avance();
                closed = true;
                break;
            }
            if (courant() == '\n') break;
        }
        char x = avance();
        if (x == '\\' && p_ < s_.size()) {
            char e = avance();
            switch (e) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case '0': out.push_back('\0'); break;
                case '\\': out.push_back('\\'); break;
                case '"': out.push_back('"'); break;
                case '\'': out.push_back('\''); break;
                case 'u': {
                    if (p_ + 4 <= s_.size()) {
                        std::string hex = s_.substr(p_, 4);
                        try {
                            uint32_t cp = static_cast<uint32_t>(std::stoul(hex, nullptr, 16));
                            for (int i = 0; i < 4; ++i) avance();
                            out += utf8Encode(cp);
                        } catch (...) {
                            out += "\\u";
                        }
                    } else {
                        out += "\\u";
                    }
                    break;
                }
                default: out.push_back(e); break;
            }
        } else {
            out.push_back(x);
        }
    }
    if (!closed) {
        SourceLoc loc{fichier_, startLine, startCol, ligne_, col_};
        if (diags) diags->erreur("E1001", "Chaîne de caractères non terminée.", loc);
        else throw HexalError("E1001", "Chaîne de caractères non terminée.", loc);
    }
    return out;
}

std::vector<Token> Lexer::analyser(DiagnosticList* diags) {
    std::vector<Token> out;
    auto push = [&](TokenKind k, std::string txt, int sl, int sc, int64_t iv = 0, double fv = 0.0) {
        Token t;
        t.kind = k;
        t.texte = std::move(txt);
        t.valEntier = iv;
        t.valDecimal = fv;
        t.loc = SourceLoc{fichier_, sl, sc, ligne_, col_};
        out.push_back(std::move(t));
    };

    while (p_ < s_.size()) {
        int sl = ligne_, sc = col_;
        char c = courant();

        if (c == ' ' || c == '\t' || c == '\r') {
            avance();
            continue;
        }
        if (c == '\n') {
            avance();
            if (nesting_ == 0) push(TokenKind::FinLigne, "\n", sl, sc);
            continue;
        }
        if (c == ';') {
            avance();
            push(TokenKind::FinLigne, ";", sl, sc);
            continue;
        }
        // Set literal #{ vs line comment #
        if (c == '#') {
            if (suivant() == '{') {
                avance(); avance();
                ++nesting_;
                push(TokenKind::EnsembleOuvr, "#{", sl, sc);
                continue;
            }
            while (p_ < s_.size() && courant() != '\n') avance();
            continue;
        }

        // f-string: f"..." or f'...'
        if (c == 'f' && (suivant() == '"' || suivant() == '\'')) {
            avance(); // 'f'
            char delim = avance();
            bool triple = (courant() == delim && suivant() == delim);
            if (triple) { avance(); avance(); }
            std::string raw = lireChaine(delim, triple, sl, sc, diags);
            push(TokenKind::FTexte, std::move(raw), sl, sc);
            continue;
        }

        // Regular string: "...", '...', """...""", '''...'''
        if (c == '"' || c == '\'') {
            char delim = avance();
            bool triple = (courant() == delim && suivant() == delim);
            if (triple) { avance(); avance(); }
            std::string val = lireChaine(delim, triple, sl, sc, diags);
            push(TokenKind::Texte, std::move(val), sl, sc);
            continue;
        }

        // Numbers: integers (decimal, 0x hex, 0b bin) & floats
        if (std::isdigit(static_cast<unsigned char>(c))) {
            std::string raw;
            bool isFloat = false;
            int base = 10;
            if (c == '0' && (suivant() == 'x' || suivant() == 'X')) {
                avance(); avance();
                base = 16;
                while (p_ < s_.size() && (std::isxdigit(static_cast<unsigned char>(courant())) || courant() == '_')) {
                    char ch = avance();
                    if (ch != '_') raw.push_back(ch);
                }
            } else if (c == '0' && (suivant() == 'b' || suivant() == 'B')) {
                avance(); avance();
                base = 2;
                while (p_ < s_.size() && (courant() == '0' || courant() == '1' || courant() == '_')) {
                    char ch = avance();
                    if (ch != '_') raw.push_back(ch);
                }
            } else {
                while (p_ < s_.size() && (std::isdigit(static_cast<unsigned char>(courant())) || courant() == '_')) {
                    char ch = avance();
                    if (ch != '_') raw.push_back(ch);
                }
                if (courant() == '.' && std::isdigit(static_cast<unsigned char>(suivant()))) {
                    isFloat = true;
                    raw.push_back(avance());
                    while (p_ < s_.size() && (std::isdigit(static_cast<unsigned char>(courant())) || courant() == '_')) {
                        char ch = avance();
                        if (ch != '_') raw.push_back(ch);
                    }
                }
                if (courant() == 'e' || courant() == 'E') {
                    isFloat = true;
                    raw.push_back(avance());
                    if (courant() == '+' || courant() == '-') raw.push_back(avance());
                    while (p_ < s_.size() && std::isdigit(static_cast<unsigned char>(courant()))) {
                        raw.push_back(avance());
                    }
                }
            }
            try {
                if (isFloat) {
                    double d = std::stod(raw);
                    push(TokenKind::Decimal, raw, sl, sc, 0, d);
                } else {
                    int64_t v = std::stoll(raw, nullptr, base);
                    push(TokenKind::Entier, raw, sl, sc, v, static_cast<double>(v));
                }
            } catch (...) {
                SourceLoc loc{fichier_, sl, sc, ligne_, col_};
                if (diags) diags->erreur("E1002", "Nombre invalide : '" + raw + "'.", loc);
                else throw HexalError("E1002", "Nombre invalide : '" + raw + "'.", loc);
            }
            continue;
        }

        // Identifiers & UTF-8 words
        if (estDebutIdent(static_cast<unsigned char>(c))) {
            size_t start = p_;
            avance();
            while (p_ < s_.size() && estSuiteIdent(static_cast<unsigned char>(courant()))) avance();
            push(TokenKind::Ident, s_.substr(start, p_ - start), sl, sc);
            continue;
        }

        // Operators and delimiters
        avance();
        switch (c) {
            case '+':
                if (courant() == '=') { avance(); push(TokenKind::PlusEgal, "+=", sl, sc); }
                else push(TokenKind::Plus, "+", sl, sc);
                break;
            case '-':
                if (courant() == '=') { avance(); push(TokenKind::MoinsEgal, "-=", sl, sc); }
                else if (courant() == '>') { avance(); push(TokenKind::Fleche, "->", sl, sc); }
                else push(TokenKind::Moins, "-", sl, sc);
                break;
            case '*':
                if (courant() == '*') {
                    avance();
                    if (courant() == '=') { avance(); push(TokenKind::EtoileEtoileEgal, "**=", sl, sc); }
                    else push(TokenKind::EtoileEtoile, "**", sl, sc);
                } else if (courant() == '=') {
                    avance(); push(TokenKind::EtoileEgal, "*=", sl, sc);
                } else {
                    push(TokenKind::Etoile, "*", sl, sc);
                }
                break;
            case '/':
                if (courant() == '/') {
                    avance();
                    if (courant() == '=') { avance(); push(TokenKind::BarreBarreEgal, "//=", sl, sc); }
                    else push(TokenKind::BarreBarre, "//", sl, sc);
                } else if (courant() == '=') {
                    avance(); push(TokenKind::BarreEgal, "/=", sl, sc);
                } else {
                    push(TokenKind::Barre, "/", sl, sc);
                }
                break;
            case '%':
                if (courant() == '=') { avance(); push(TokenKind::PourcentEgal, "%=", sl, sc); }
                else push(TokenKind::Pourcent, "%", sl, sc);
                break;
            case '=':
                if (courant() == '=') { avance(); push(TokenKind::EgalEgal, "==", sl, sc); }
                else if (courant() == '>') { avance(); push(TokenKind::FlecheDouble, "=>", sl, sc); }
                else push(TokenKind::Egal, "=", sl, sc);
                break;
            case '!':
                if (courant() == '=') { avance(); push(TokenKind::Different, "!=", sl, sc); }
                else push(TokenKind::Non, "!", sl, sc);
                break;
            case '<':
                if (courant() == '=') { avance(); push(TokenKind::InferieurEgal, "<=", sl, sc); }
                else push(TokenKind::Inferieur, "<", sl, sc);
                break;
            case '>':
                if (courant() == '=') { avance(); push(TokenKind::SuperieurEgal, ">=", sl, sc); }
                else push(TokenKind::Superieur, ">", sl, sc);
                break;
            case '?':
                if (courant() == '?') { avance(); push(TokenKind::DoubleInterro, "??", sl, sc); }
                else push(TokenKind::Interrogation, "?", sl, sc);
                break;
            case '(': ++nesting_; push(TokenKind::ParentheseG, "(", sl, sc); break;
            case ')': if (nesting_ > 0) --nesting_; push(TokenKind::ParentheseD, ")", sl, sc); break;
            case '[': ++nesting_; push(TokenKind::CrochetG, "[", sl, sc); break;
            case ']': if (nesting_ > 0) --nesting_; push(TokenKind::CrochetD, "]", sl, sc); break;
            case '{': ++nesting_; push(TokenKind::AccoladeG, "{", sl, sc); break;
            case '}': if (nesting_ > 0) --nesting_; push(TokenKind::AccoladeD, "}", sl, sc); break;
            case ',': push(TokenKind::Virgule, ",", sl, sc); break;
            case ':': push(TokenKind::DeuxPoints, ":", sl, sc); break;
            case '.': push(TokenKind::Point, ".", sl, sc); break;
            default: {
                SourceLoc loc{fichier_, sl, sc, ligne_, col_};
                std::string msg = std::string("Caractère inconnu '") + c + "'.";
                if (diags) diags->erreur("E1003", msg, loc);
                else throw HexalError("E1003", msg, loc);
                break;
            }
        }
    }
    push(TokenKind::Fin, "", ligne_, col_);
    return out;
}

} // namespace hexal
