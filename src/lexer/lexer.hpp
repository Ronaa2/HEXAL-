#pragma once

#include "common/diagnostic.hpp"
#include "lexer/token.hpp"

#include <string>
#include <vector>

namespace hexal {

class Lexer {
public:
    Lexer(std::string source, std::string fichier = "<source>");
    std::vector<Token> analyser(DiagnosticList* diags = nullptr);

private:
    std::string s_;
    std::string fichier_;
    size_t p_ = 0;
    int ligne_ = 1;
    int col_ = 1;
    int nesting_ = 0; // tracks (), [], {} so newlines inside collections/calls are ignored

    char courant() const { return p_ < s_.size() ? s_[p_] : '\0'; }
    char suivant(size_t offset = 1) const { return (p_ + offset) < s_.size() ? s_[p_ + offset] : '\0'; }
    char avance();
    bool estDebutIdent(unsigned char c) const;
    bool estSuiteIdent(unsigned char c) const;
    std::string lireChaine(char delim, bool triple, int startLine, int startCol, DiagnosticList* diags);
};

} // namespace hexal
