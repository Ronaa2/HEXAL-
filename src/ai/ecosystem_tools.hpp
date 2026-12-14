#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace hexal {

// ============================================================================
// HEXAL 3.1.0 — Outils d'écosystème :
//   - Générateur automatique de documentation Markdown & HTML (Nouveauté 10)
//   - Gestionnaire officiel de plugins `plugin.toml` (Nouveauté 11)
//   - Rechargement à chaud contrôlé `hexal surveiller` (Nouveauté 12)
//   - Générateur de clients API OpenAPI 3.0/3.1 YAML/JSON (Nouveauté 14)
// ============================================================================

// Feature 10: Automatic Markdown + HTML Documentation Generator from .hex code
bool genererDocumentationProjet(const std::filesystem::path& sourcePath,
                                const std::filesystem::path& sortieDir,
                                std::string& rapport);

// Feature 11: Official Plugin Manager (user-space, zero admin rights)
struct PluginManifest {
    std::string nom;
    std::string version = "0.1.0";
    std::string description;
    std::string auteur;
    int abiMin = 200;
    std::string entree = "plugin.hex";
    bool permFichiers = false;
    bool permReseau = false;
    bool permSysteme = false;
    std::vector<std::pair<std::string, std::string>> dependances;
    std::string sha256;

    static bool charger(const std::filesystem::path& tomlPath, PluginManifest& out, std::string& erreur);
};

class PluginManager {
public:
    static std::filesystem::path dossierPluginsUtilisateur();
    static bool creerPlugin(const std::filesystem::path& dossierCible, const std::string& nom, std::string& message);
    static bool installerPlugin(const std::filesystem::path& sourceDir, std::string& message);
    static bool supprimerPlugin(const std::string& nom, std::string& message);
    static std::string listerPlugins(bool asJson);
    static bool inspecterPlugin(const std::string& nom, std::string& sortie, bool asJson);
};

// Feature 14: OpenAPI 3.0/3.1 (YAML & JSON) -> Typed HEXAL Client Generator
bool genererClientOpenApi(const std::filesystem::path& specPath,
                          const std::filesystem::path& sortiePath,
                          std::string& rapport);

} // namespace hexal
