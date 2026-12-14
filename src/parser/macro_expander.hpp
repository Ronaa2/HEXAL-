#pragma once

#include "common/diagnostic.hpp"
#include "parser/ast.hpp"

namespace hexal {

// ============================================================================
// HEXAL 3.1.0 — Expanseur de macros contrôlé à la compilation
// - Expansion sûre sur l'AST avant l'analyse sémantique (Sema vérifie tout).
// - Limite stricte de profondeur de récursion (MAX_MACRO_DEPTH = 32 -> E2015).
// - Vérification stricte d'arité (E2016) et hygiène des variables locales.
// ============================================================================

class MacroExpander {
public:
    static constexpr int MAX_MACRO_DEPTH = 32;

    // Expands all macros declared in `prog` in-place.
    // Preserves non-macro statements and reports clear French diagnostics on errors.
    static void etendre(Programme& prog, DiagnosticList& diags);
};

} // namespace hexal
