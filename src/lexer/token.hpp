#pragma once

#include "common/diagnostic.hpp"

#include <cstdint>
#include <string>

namespace hexal {

enum class TokenKind {
    Fin,
    FinLigne,

    // Literals
    Entier,
    Decimal,
    Texte,
    FTexte,
    Ident,

    // Arithmetic & Bitwise
    Plus,
    Moins,
    Etoile,
    EtoileEtoile,   // **
    Barre,          // /
    BarreBarre,     // //
    Pourcent,       // %

    // Assignment
    Egal,
    PlusEgal,
    MoinsEgal,
    EtoileEgal,
    BarreEgal,
    BarreBarreEgal,
    PourcentEgal,
    EtoileEtoileEgal,

    // Comparison & Logical
    EgalEgal,
    Different,
    Inferieur,
    InferieurEgal,
    Superieur,
    SuperieurEgal,
    Non,            // !
    Interrogation,  // ?
    DoubleInterro,  // ??

    // Delimiters & Arrows
    ParentheseG,
    ParentheseD,
    CrochetG,
    CrochetD,
    AccoladeG,
    AccoladeD,
    EnsembleOuvr,   // #{
    Virgule,
    DeuxPoints,
    Point,
    Fleche,         // ->
    FlecheDouble    // =>
};

struct Token {
    TokenKind kind = TokenKind::Fin;
    std::string texte;
    int64_t valEntier = 0;
    double valDecimal = 0.0;
    SourceLoc loc;
};

const char* tokenKindName(TokenKind k);

} // namespace hexal
