#pragma once

#include "common/diagnostic.hpp"
#include "sema/modules.hpp"

#include <string>
#include <vector>

namespace hexal {

struct SecurityFinding {
    std::string code;       // SEC001..SEC007
    std::string gravite;    // "critique", "haute", "moyenne", "basse"
    std::string titre;
    std::string message;
    std::string recommandation;
    SourceLoc loc;
};

struct SecurityReport {
    std::vector<SecurityFinding> findings;
    int critiques = 0;
    int hautes = 0;
    int moyennes = 0;
    int basses = 0;

    bool aRisquesCritiquesOuHauts() const { return critiques > 0 || hautes > 0; }
    std::string formaterTexte() const;
    std::string versJson() const;
};

// Scans all parsed modules (AST + source) for common security vulnerabilities.
SecurityReport analyserSecurite(const std::vector<LoadedModule>& modules);

} // namespace hexal
