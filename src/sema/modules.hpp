#pragma once

#include "common/diagnostic.hpp"
#include "parser/ast.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hexal {

struct DependanceSpec {
    std::string nom;
    std::string version;
    std::string chemin;
};

struct HexalManifest {
    std::string nom;
    std::string version = "0.1.0";
    std::string description;
    std::string auteur;
    std::string pointEntree = "src/principal.hex";
    std::string typeProjet = "executable"; // "executable" ou "bibliotheque"
    std::string optimisation = "release";
    std::string cible = "windows-x64";
    std::vector<DependanceSpec> dependances;

    static bool charger(const std::filesystem::path& cheminToml, HexalManifest& out, std::string& erreur);
    bool sauvegarder(const std::filesystem::path& cheminToml, std::string& erreur) const;
};

struct LoadedModule {
    std::string nom;         // logical module name e.g. "utils"
    std::string chemin;      // resolved filesystem path
    std::string source;
    Programme ast;
};

class ModuleResolver {
public:
    static bool estModuleStandard(const std::string& nom);
    static const std::vector<std::string>& modulesStandards();

    // Resolves and parses the entry file and all transitively imported local/package modules
    // in dependency order (dependencies first, entry module last).
    bool chargerGraphe(const std::filesystem::path& entree,
                       std::vector<LoadedModule>& ordreChargement,
                       DiagnosticList& diags);

    // Resolve a single module name from a base directory.
    static bool resoudreCheminModule(const std::string& nomModule,
                                     const std::filesystem::path& dossierBase,
                                     std::filesystem::path& outPath);

private:
    std::unordered_set<std::string> enCours_;
    std::unordered_set<std::string> charges_;

    bool chargerRec(const std::string& nomLogique,
                    const std::filesystem::path& fichier,
                    std::vector<LoadedModule>& ordre,
                    DiagnosticList& diags,
                    const SourceLoc& importLoc);
};

// Package manager helpers
class PackageManager {
public:
    static bool creerProjet(const std::filesystem::path& dossier, const std::string& nom, std::string& message,
                            const std::string& modele = "console");
    static bool installerPaquet(const std::filesystem::path& dossierProjet, const std::string& spec, std::string& message);
    static bool installerToutesDependances(const std::filesystem::path& dossierProjet, std::string& message);
    static bool supprimerPaquet(const std::filesystem::path& dossierProjet, const std::string& nom, std::string& message);
    static bool verifierDependances(const std::filesystem::path& dossierProjet, std::string& rapport, bool asJson = false);
    static std::string calculerSha256Fichier(const std::filesystem::path& chemin);
    static std::string calculerSha256Dossier(const std::filesystem::path& dossier);
    static bool verifierSemver(const std::string& version, const std::string& contrainte);
};

} // namespace hexal
