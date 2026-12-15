#include "sema/modules.hpp"
#include "common/hx_version.hpp"
#include "lexer/lexer.hpp"
#include "parser/macro_expander.hpp"
#include "parser/parser.hpp"
#include "runtime/hx_internal.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace hexal {

static std::string trimStr(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

static std::string unquote(const std::string& s) {
    std::string t = trimStr(s);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

bool HexalManifest::charger(const fs::path& cheminToml, HexalManifest& out, std::string& erreur) {
    std::ifstream f(cheminToml, std::ios::binary);
    if (!f) {
        erreur = "Impossible d'ouvrir le manifeste : " + cheminToml.string();
        return false;
    }
    out = HexalManifest{};
    std::string section;
    std::string line;
    while (std::getline(f, line)) {
        // Strip comments outside quotes
        bool inQ = false;
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '"') inQ = !inQ;
            else if (line[i] == '#' && !inQ) { line.resize(i); break; }
        }
        line = trimStr(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            section = trimStr(line.substr(1, line.size() - 2));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trimStr(line.substr(0, eq));
        std::string val = trimStr(line.substr(eq + 1));

        if (section.empty() || section == "projet") {
            if (key == "nom") out.nom = unquote(val);
            else if (key == "version") out.version = unquote(val);
            else if (key == "description") out.description = unquote(val);
            else if (key == "auteur") out.auteur = unquote(val);
            else if (key == "point_entree") out.pointEntree = unquote(val);
            else if (key == "type") out.typeProjet = unquote(val);
        } else if (section == "compilation") {
            if (key == "optimisation") out.optimisation = unquote(val);
            else if (key == "cible") out.cible = unquote(val);
        } else if (section == "dependances") {
            DependanceSpec dep;
            dep.nom = key;
            if (!val.empty() && val.front() == '{' && val.back() == '}') {
                std::string inner = val.substr(1, val.size() - 2);
                std::istringstream iss(inner);
                std::string part;
                while (std::getline(iss, part, ',')) {
                    size_t peq = part.find('=');
                    if (peq == std::string::npos) continue;
                    std::string pk = trimStr(part.substr(0, peq));
                    std::string pv = unquote(part.substr(peq + 1));
                    if (pk == "version") dep.version = pv;
                    else if (pk == "chemin") dep.chemin = pv;
                }
            } else {
                dep.version = unquote(val);
            }
            out.dependances.push_back(std::move(dep));
        }
    }
    if (out.nom.empty()) out.nom = cheminToml.parent_path().filename().string();
    return true;
}

bool HexalManifest::sauvegarder(const fs::path& cheminToml, std::string& erreur) const {
    std::ofstream f(cheminToml, std::ios::binary | std::ios::trunc);
    if (!f) {
        erreur = "Impossible d'écrire " + cheminToml.string();
        return false;
    }
    f << "[projet]\n";
    f << "nom = \"" << nom << "\"\n";
    f << "version = \"" << version << "\"\n";
    if (!description.empty()) f << "description = \"" << description << "\"\n";
    if (!auteur.empty()) f << "auteur = \"" << auteur << "\"\n";
    f << "point_entree = \"" << pointEntree << "\"\n";
    f << "type = \"" << typeProjet << "\"\n\n";
    f << "[compilation]\n";
    f << "optimisation = \"" << optimisation << "\"\n";
    f << "cible = \"" << cible << "\"\n\n";
    f << "[dependances]\n";
    for (const auto& dep : dependances) {
        if (!dep.chemin.empty()) {
            f << dep.nom << " = { chemin = \"" << dep.chemin << "\"";
            if (!dep.version.empty()) f << ", version = \"" << dep.version << "\"";
            f << " }\n";
        } else {
            f << dep.nom << " = \"" << (dep.version.empty() ? "*" : dep.version) << "\"\n";
        }
    }
    return true;
}

const std::vector<std::string>& ModuleResolver::modulesStandards() {
    static const std::vector<std::string> mods = {
        "math", "texte", "fichiers", "systeme", "reseau", "json",
        "regex", "crypto", "journal", "compression", "tests", "concurrence",
        "interface", "fenetres", "notifications", "presse_papiers",
        "audio", "images", "graphique", "base_de_donnees",
        "temps", "processus", "ffi",
        "serveur", "auth", "xml", "ia", "graphique3d",
        "evenements", "configuration", "serialisation"
    };
    return mods;
}

bool ModuleResolver::estModuleStandard(const std::string& nom) {
    const auto& mods = modulesStandards();
    return std::find(mods.begin(), mods.end(), nom) != mods.end();
}

bool ModuleResolver::resoudreCheminModule(const std::string& nomModule,
                                          const fs::path& dossierBase,
                                          fs::path& outPath) {
    std::string rel = nomModule;
    std::replace(rel.begin(), rel.end(), '.', '/');
    std::vector<fs::path> candidats;
    if (rel.size() >= 4 && rel.substr(rel.size() - 4) == ".hex") {
        candidats.push_back(dossierBase / fs::u8path(rel));
    } else {
        candidats.push_back(dossierBase / fs::u8path(rel + ".hex"));
        candidats.push_back(dossierBase / fs::u8path(rel) / "index.hex");
        candidats.push_back(dossierBase / "src" / fs::u8path(rel + ".hex"));
        candidats.push_back(dossierBase.parent_path() / "src" / fs::u8path(rel + ".hex"));
    }

    // Check installed packages in current dir or parent project root
    fs::path probe = dossierBase;
    for (int depth = 0; depth < 5 && !probe.empty(); ++depth) {
        fs::path pkgDir = probe / "paquets_hexal" / fs::u8path(nomModule);
        if (fs::exists(pkgDir)) {
            HexalManifest man;
            std::string err;
            if (fs::exists(pkgDir / "hexal.toml") && HexalManifest::charger(pkgDir / "hexal.toml", man, err)) {
                candidats.push_back(pkgDir / fs::u8path(man.pointEntree));
            }
            candidats.push_back(pkgDir / "src" / "index.hex");
            candidats.push_back(pkgDir / "src" / "principal.hex");
            candidats.push_back(pkgDir / "index.hex");
            candidats.push_back(pkgDir / fs::u8path(nomModule + ".hex"));
        }
        // Check project-local plugins in plugins_hexal/
        fs::path locPlug = probe / "plugins_hexal" / fs::u8path(nomModule);
        if (fs::exists(locPlug)) {
            candidats.push_back(locPlug / "plugin.hex");
            candidats.push_back(locPlug / "src" / "index.hex");
            candidats.push_back(locPlug / fs::u8path(nomModule + ".hex"));
        }
        if (probe == probe.parent_path()) break;
        probe = probe.parent_path();
    }

    // Check user-space installed HEXAL 3.1 plugins (HEXAL_PLUGINS_DIR, %LOCALAPPDATA%/HEXAL/plugins or ~/.hexal/plugins)
    {
        fs::path userPlugins;
        if (const char* overrideDir = std::getenv("HEXAL_PLUGINS_DIR"); overrideDir && *overrideDir) {
            userPlugins = fs::u8path(overrideDir) / fs::u8path(nomModule);
        } else if (const char* localApp = std::getenv("LOCALAPPDATA"); localApp && *localApp) {
            userPlugins = fs::u8path(localApp) / "HEXAL" / "plugins" / fs::u8path(nomModule);
        } else if (const char* home = std::getenv("HOME"); home && *home) {
            userPlugins = fs::u8path(home) / ".hexal" / "plugins" / fs::u8path(nomModule);
        }
        if (!userPlugins.empty() && fs::exists(userPlugins)) {
            candidats.push_back(userPlugins / "plugin.hex");
            candidats.push_back(userPlugins / "src" / "index.hex");
            candidats.push_back(userPlugins / fs::u8path(nomModule + ".hex"));
        }
    }

    for (const auto& c : candidats) {
        std::error_code ec;
        if (fs::is_regular_file(c, ec)) {
            outPath = fs::weakly_canonical(c, ec);
            if (ec) outPath = fs::absolute(c, ec);
            return true;
        }
    }
    return false;
}

bool ModuleResolver::chargerGraphe(const fs::path& entree,
                                   std::vector<LoadedModule>& ordreChargement,
                                   DiagnosticList& diags) {
    enCours_.clear();
    charges_.clear();
    ordreChargement.clear();
    std::error_code ec;
    fs::path abs = fs::weakly_canonical(entree, ec);
    if (ec) abs = fs::absolute(entree, ec);
    return chargerRec("__principal__", abs, ordreChargement, diags, SourceLoc{entree.string(), 1, 1, 1, 1});
}

bool ModuleResolver::chargerRec(const std::string& nomLogique,
                                const fs::path& fichier,
                                std::vector<LoadedModule>& ordre,
                                DiagnosticList& diags,
                                const SourceLoc& importLoc) {
    std::string key = fichier.string();
    if (charges_.count(key)) return true;
    if (enCours_.count(key)) {
        diags.erreur("E3101", "Importation circulaire détectée pour le module '" + nomLogique + "'.", importLoc);
        return false;
    }

    std::ifstream f(fichier, std::ios::binary);
    if (!f) {
        diags.erreur("E3102", "Impossible d'ouvrir le fichier module '" + fichier.string() + "'.", importLoc);
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string src = ss.str();

    enCours_.insert(key);

    Lexer lex(src, fichier.string());
    auto toks = lex.analyser(&diags);
    if (diags.contientErreurs()) { enCours_.erase(key); return false; }

    Parser parser(std::move(toks), fichier.string(), &diags);
    Programme ast = parser.analyser();
    if (diags.contientErreurs()) { enCours_.erase(key); return false; }

    // Controlled compile-time macro expansion (HEXAL 3.1.0)
    MacroExpander::etendre(ast, diags);
    if (diags.contientErreurs()) { enCours_.erase(key); return false; }

    fs::path baseDir = fichier.parent_path();
    for (const auto& stmt : ast.instructions) {
        if (auto imp = std::dynamic_pointer_cast<ImporterStmt>(stmt)) {
            if (estModuleStandard(imp->module)) continue;
            fs::path modPath;
            if (!resoudreCheminModule(imp->module, baseDir, modPath)) {
                diags.erreur("E3103", "Module introuvable : '" + imp->module + "'.", imp->loc,
                             "Vérifiez le nom du module ou installez-le avec 'hexal installer'.");
                continue;
            }
            chargerRec(imp->module, modPath, ordre, diags, imp->loc);
        }
    }

    enCours_.erase(key);
    charges_.insert(key);

    LoadedModule lm;
    lm.nom = nomLogique;
    lm.chemin = fichier.string();
    lm.source = std::move(src);
    lm.ast = std::move(ast);
    ordre.push_back(std::move(lm));
    return !diags.contientErreurs();
}

// ============================================================================
// Package Manager & Project Scaffolding
// ============================================================================

static std::vector<int> parseSemverNums(const std::string& v) {
    std::vector<int> nums = {0, 0, 0};
    std::string clean = v;
    while (!clean.empty() && !std::isdigit(static_cast<unsigned char>(clean[0]))) clean.erase(clean.begin());
    std::istringstream iss(clean);
    std::string part;
    int idx = 0;
    while (std::getline(iss, part, '.') && idx < 3) {
        try { nums[idx++] = std::stoi(part); } catch (...) {}
    }
    return nums;
}

bool PackageManager::verifierSemver(const std::string& version, const std::string& contrainte) {
    std::string c = trimStr(contrainte);
    if (c.empty() || c == "*") return true;
    auto v = parseSemverNums(version);
    if (c.rfind(">=", 0) == 0) return v >= parseSemverNums(c.substr(2));
    if (c.rfind("<=", 0) == 0) return v <= parseSemverNums(c.substr(2));
    if (c.rfind(">", 0) == 0) return v > parseSemverNums(c.substr(1));
    if (c.rfind("<", 0) == 0) return v < parseSemverNums(c.substr(1));
    if (c.rfind("^", 0) == 0) {
        auto base = parseSemverNums(c.substr(1));
        return v[0] == base[0] && v >= base;
    }
    return v == parseSemverNums(c);
}

bool PackageManager::creerProjet(const fs::path& dossier, const std::string& nom, std::string& message,
                                 const std::string& modele) {
    if (nom.empty() || nom.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos) {
        message = "Nom de projet invalide : utilisez des lettres, chiffres, tirets ou soulignements.";
        return false;
    }
    if (modele != "console" && modele != "widgets" && modele != "quick" &&
        modele != "bibliotheque" && modele != "api" && modele != "serveur" && modele != "multiplateforme") {
        message = "Modèle inconnu '" + modele + "'. Modèles disponibles : console, widgets, quick, bibliotheque, api, serveur, multiplateforme.";
        return false;
    }
    std::error_code ec;
    if (fs::exists(dossier, ec)) {
        message = "Le dossier '" + dossier.string() + "' existe déjà.";
        return false;
    }
    fs::create_directories(dossier / "src", ec);
    fs::create_directories(dossier / "ressources" / "images", ec);
    fs::create_directories(dossier / "ressources" / "icones", ec);
    fs::create_directories(dossier / "ressources" / "styles", ec);
    fs::create_directories(dossier / "tests", ec);
    fs::create_directories(dossier / "docs", ec);
    fs::create_directories(dossier / "dist", ec);
    if (ec) { message = "Impossible de créer le projet : " + ec.message(); return false; }

    HexalManifest man;
    man.nom = nom;
    man.version = "0.1.0";
    man.description = "Projet HEXAL " HEXAL_VERSION_STR " (" + modele + ") : " + nom;
    man.pointEntree = (modele == "bibliotheque") ? "src/index.hex" : "src/principal.hex";
    man.typeProjet = (modele == "bibliotheque") ? "bibliotheque" : "executable";
    if (!man.sauvegarder(dossier / "hexal.toml", message)) return false;

    // Shared logic module
    {
        std::ofstream f(dossier / "src" / "logique.hex", std::ios::binary);
        f << "# Logique métier du projet " << nom << "\n\n"
          << "fonction message_bienvenue(cible: texte) -> texte\n"
          << "    retourner f\"Bienvenue dans {cible} (HEXAL " HEXAL_VERSION_STR ") !\"\n"
          << "fin\n\n"
          << "fonction calculer_carre(n: entier) -> entier\n"
          << "    retourner n * n\n"
          << "fin\n";
    }

    if (modele == "widgets") {
        {
            std::ofstream f(dossier / "src" / "interface.hex", std::ios::binary);
            f << "# Interface Qt 6 Widgets pour " << nom << "\n"
              << "importer interface\n"
              << "importer logique\n\n"
              << "fonction construire_fenetre(auto_test: booleen = faux)\n"
              << "    variable fenetre = interface.creer_fenetre(\n"
              << "        titre = \"" << nom << " — HEXAL 3.1\",\n"
              << "        largeur = 760,\n"
              << "        hauteur = 480,\n"
              << "        theme = \"sombre\"\n"
              << "    )\n"
              << "    variable carte = interface.carte(titre = \"" << nom << "\")\n"
              << "    variable clics = 0\n"
              << "    variable titre = interface.texte(logique.message_bienvenue(\"" << nom << "\"), taille = 14, gras = vrai)\n"
              << "    variable compteur = interface.texte(\"Clics : 0\")\n"
              << "    variable bouton = interface.bouton(\"Incrémenter\")\n"
              << "    bouton.quand_clique(fonction()\n"
              << "        clics += 1\n"
              << "        compteur.definir_texte(f\"Clics : {clics}\")\n"
              << "        bouton.animer(propriete = \"opacite\", debut = 0.65, valeur = 1.0, duree = 180, courbe = \"ease_out\")\n"
              << "    fin)\n"
              << "    carte.ajouter(titre)\n"
              << "    carte.ajouter(compteur)\n"
              << "    carte.ajouter(bouton)\n"
              << "    fenetre.ajouter(carte)\n"
              << "    si auto_test alors\n"
              << "        interface.differe(20, fonction()\n"
              << "            bouton.cliquer()\n"
              << "            afficher(\"WIDGETS_OK=\", clics)\n"
              << "            fenetre.fermer()\n"
              << "            interface.quitter(0)\n"
              << "        fin)\n"
              << "    fin\n"
              << "    retourner fenetre\n"
              << "fin\n";
        }
        {
            std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
            f << "# Point d'entrée Qt 6 Widgets de " << nom << "\n"
              << "importer interface\n"
              << "importer systeme\n"
              << "importer interface comme gui\n"
              << "depuis \"interface.hex\" importer construire_fenetre\n\n"
              << "variable auto_test = \"--auto-test\" dans systeme.arguments()\n"
              << "construire_fenetre(auto_test)\n"
              << "gui.lancer()\n";
        }
        // Fix clean module name (avoid shadowing standard module `interface`!)
        {
            std::ofstream f(dossier / "src" / "vue.hex", std::ios::binary);
            std::ifstream src(dossier / "src" / "interface.hex", std::ios::binary);
            f << src.rdbuf();
        }
        fs::remove(dossier / "src" / "interface.hex", ec);
        {
            std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
            f << "# Point d'entrée Qt 6 Widgets de " << nom << "\n"
              << "importer interface\n"
              << "importer systeme\n"
              << "importer vue\n\n"
              << "variable auto_test = \"--auto-test\" dans systeme.arguments()\n"
              << "vue.construire_fenetre(auto_test)\n"
              << "interface.lancer()\n";
        }
    } else if (modele == "quick") {
        {
            std::ofstream f(dossier / "ressources" / "styles" / "vue.qml", std::ios::binary);
            f << "import QtQuick\n\n"
              << "Rectangle {\n"
              << "    width: 720; height: 440; color: \"#141824\"\n"
              << "    property string titre: \"" << nom << " (Qt Quick)\"\n"
              << "    Column {\n"
              << "        anchors.centerIn: parent; spacing: 16\n"
              << "        Text { text: titre; color: \"#e6edf7\"; font.pixelSize: 26; font.bold: true }\n"
              << "        Rectangle {\n"
              << "            width: 220; height: 48; radius: 10; color: \"#4f7cff\"\n"
              << "            Text { anchors.centerIn: parent; text: \"Envoyer vers HEXAL\"; color: \"white\"; font.bold: true }\n"
              << "            MouseArea { anchors.fill: parent; onClicked: hexal.emettre(\"action\", \"clic_qml\") }\n"
              << "        }\n"
              << "    }\n"
              << "}\n";
        }
        {
            std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
            f << "# Point d'entrée Qt Quick / QML de " << nom << "\n"
              << "importer interface\n"
              << "importer systeme\n\n"
              << "variable vue = interface.creer_vue_qml(\n"
              << "    source = \"ressources/styles/vue.qml\",\n"
              << "    titre = \"" << nom << "\",\n"
              << "    largeur = 720,\n"
              << "    hauteur = 440\n"
              << ")\n"
              << "vue.connecter_signal(\"action\", fonction(msg)\n"
              << "    afficher(\"Signal QML reçu :\", msg)\n"
              << "fin)\n"
              << "si \"--auto-test\" dans systeme.arguments() alors\n"
              << "    interface.differe(30, fonction()\n"
              << "        vue.emettre_test(\"action\", \"test_ok\")\n"
              << "        vue.fermer()\n"
              << "        interface.quitter(0)\n"
              << "    fin)\n"
              << "fin\n"
              << "interface.lancer()\n";
        }
    } else if (modele == "bibliotheque") {
        {
            std::ofstream f(dossier / "src" / "index.hex", std::ios::binary);
            f << "# Bibliothèque réutilisable HEXAL : " << nom << "\n"
              << "depuis logique importer message_bienvenue, calculer_carre\n\n"
              << "fonction version_bib() -> texte\n"
              << "    retourner \"0.1.0\"\n"
              << "fin\n";
        }
    } else if (modele == "api") {
        {
            std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
            f << "# Client API asynchrone HEXAL 3.1 : " << nom << "\n"
              << "importer reseau\n"
              << "importer json\n"
              << "importer logique\n\n"
              << "afficher(logique.message_bienvenue(\"" << nom << "\"))\n"
              << "afficher(\"Client API prêt (utilisez reseau.get_async / json.analyser).\")\n";
        }
    } else if (modele == "serveur") {
        {
            std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
            f << "# Serveur HTTP HEXAL 3.1 : " << nom << "\n"
              << "importer reseau\n"
              << "importer json\n"
              << "importer systeme\n\n"
              << "fonction gerer(req)\n"
              << "    retourner {\n"
              << "        \"statut\": 200,\n"
              << "        \"type\": \"application/json; charset=utf-8\",\n"
              << "        \"corps\": json.serialiser({\"service\": \"" << nom << "\", \"chemin\": req[\"chemin\"]})\n"
              << "    }\n"
              << "fin\n\n"
              << "si \"--auto-test\" dans systeme.arguments() alors\n"
              << "    variable srv = reseau.creer_serveur_http(0)\n"
              << "    afficher(\"SERVEUR_PORT=\", reseau.port_serveur(srv))\n"
              << "    reseau.fermer_serveur(srv)\n"
              << "sinon\n"
              << "    afficher(\"Serveur " << nom << " en écoute sur http://127.0.0.1:8080\")\n"
              << "    reseau.ecouter_http(8080, gerer)\n"
              << "fin\n";
        }
    } else if (modele == "multiplateforme") {
        {
            std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
            f << "# Application multiplateforme HEXAL 3.1 : " << nom << "\n"
              << "importer systeme\n"
              << "importer logique\n\n"
              << "variable mat = systeme.infos_materiel()\n"
              << "afficher(logique.message_bienvenue(\"" << nom << "\"))\n"
              << "afficher(f\"Système : {systeme.os()} ({systeme.architecture()}), CPU : {mat['coeurs_cpu']} coeurs\")\n";
        }
    } else {
        // console
        std::ofstream f(dossier / "src" / "principal.hex", std::ios::binary);
        f << "# Point d'entrée console du projet " << nom << "\n"
          << "importer logique\n\n"
          << "afficher(logique.message_bienvenue(\"" << nom << "\"))\n"
          << "afficher(\"7^2 =\", logique.calculer_carre(7))\n";
    }

    {
        std::ofstream f(dossier / "tests" / "test_principal.hex", std::ios::binary);
        f << "importer tests\n"
          << "importer logique\n\n"
          << "tests.affirmer_egal(logique.calculer_carre(6), 36, \"calculer_carre(6) == 36\")\n"
          << "afficher(\"Tests du projet " << nom << " réussis !\")\n";
    }
    {
        std::ofstream f(dossier / "docs" / "GUIDE.md", std::ios::binary);
        f << "# Documentation — " << nom << "\n\nModèle : `" << modele << "` (HEXAL " HEXAL_VERSION_STR ").\n";
    }
    {
        std::ofstream f(dossier / ".gitignore", std::ios::binary);
        f << "dist/\npaquets_hexal/\n*.exe\n*.bin\n*.elf\n*.macho\n";
    }
    {
        std::ofstream f(dossier / "README.md", std::ios::binary);
        f << "# " << nom << "\n\nProjet créé avec **HEXAL " HEXAL_VERSION_STR "** (modèle `" << modele << "`).\n\n"
          << "## Commandes\n\n"
          << "```powershell\n"
          << "hexal src/principal.hex\n"
          << "hexal construire\n"
          << "hexal publier\n"
          << "hexal tester\n"
          << "```\n";
    }
    message = "Projet HEXAL " HEXAL_VERSION_STR " (" + modele + ") créé dans : " + dossier.string();
    return true;
}

std::string PackageManager::calculerSha256Fichier(const fs::path& chemin) {
    std::ifstream f(chemin, std::ios::binary);
    if (!f) return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string data = ss.str();
    return hx_sha256_hex(reinterpret_cast<const uint8_t*>(data.data()), data.size());
}

std::string PackageManager::calculerSha256Dossier(const fs::path& dossier) {
    std::error_code ec;
    if (!fs::exists(dossier, ec)) return "";
    std::vector<fs::path> files;
    for (const auto& e : fs::recursive_directory_iterator(dossier, ec)) {
        if (e.is_regular_file(ec)) files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    std::ostringstream acc;
    for (const auto& p : files) {
        auto rel = fs::relative(p, dossier, ec).generic_string();
        acc << rel << ":" << calculerSha256Fichier(p) << "\n";
    }
    std::string s = acc.str();
    return hx_sha256_hex(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

static void writeLockFile(const fs::path& dossierProjet, const HexalManifest& man) {
    std::ofstream lock(dossierProjet / "hexal.lock", std::ios::binary | std::ios::trunc);
    lock << "# Fichier verrou HEXAL 3.1 généré automatiquement (avec intégrité SHA-256)\n";
    for (const auto& d : man.dependances) {
        fs::path pdir = dossierProjet / "paquets_hexal" / fs::u8path(d.nom);
        std::string hash = PackageManager::calculerSha256Dossier(pdir);
        lock << "[[paquet]]\nnom = \"" << d.nom << "\"\nversion = \"" << d.version
             << "\"\nsource = \"" << d.chemin << "\"\nsha256 = \"" << hash << "\"\n\n";
    }
}

static bool copyPackageDir(const fs::path& srcDir, const fs::path& dstDir, std::string& err) {
    std::error_code ec;
    fs::remove_all(dstDir, ec);
    fs::create_directories(dstDir, ec);
    for (const auto& entry : fs::recursive_directory_iterator(srcDir, ec)) {
        auto rel = fs::relative(entry.path(), srcDir, ec);
        if (rel.empty()) continue;
        std::string firstSeg = rel.begin()->string();
        if (firstSeg == "dist" || firstSeg == ".git" || firstSeg == "build") continue;
        fs::path target = dstDir / rel;
        if (entry.is_directory()) {
            fs::create_directories(target, ec);
        } else if (entry.is_regular_file()) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, ec);
        }
    }
    if (ec) { err = ec.message(); return false; }
    return true;
}

bool PackageManager::installerPaquet(const fs::path& dossierProjet, const std::string& spec, std::string& message) {
    fs::path manifestPath = dossierProjet / "hexal.toml";
    HexalManifest man;
    if (fs::exists(manifestPath)) {
        if (!HexalManifest::charger(manifestPath, man, message)) return false;
    } else {
        man.nom = dossierProjet.filename().string();
    }

    fs::path srcPath = fs::u8path(spec);
    if (!srcPath.is_absolute()) srcPath = dossierProjet / srcPath;
    std::error_code ec;
    if (!fs::exists(srcPath, ec)) {
        // Also search local registry folder ~/.hexal/paquets/<spec>
        const char* home = std::getenv("USERPROFILE");
        if (!home) home = std::getenv("HOME");
        if (home) {
            fs::path regPath = fs::path(home) / ".hexal" / "paquets" / fs::u8path(spec);
            if (fs::exists(regPath, ec)) srcPath = regPath;
        }
    }
    if (!fs::exists(srcPath, ec)) {
        message = "Paquet introuvable : '" + spec + "'. Indiquez un chemin local vers un paquet HEXAL ou placez-le dans ~/.hexal/paquets/.";
        return false;
    }

    std::string pkgName = srcPath.filename().string();
    std::string pkgVersion = "0.1.0";
    if (fs::is_directory(srcPath) && fs::exists(srcPath / "hexal.toml")) {
        HexalManifest pkgMan;
        std::string err;
        if (HexalManifest::charger(srcPath / "hexal.toml", pkgMan, err)) {
            if (!pkgMan.nom.empty()) pkgName = pkgMan.nom;
            if (!pkgMan.version.empty()) pkgVersion = pkgMan.version;
        }
    } else if (fs::is_regular_file(srcPath) && srcPath.extension() == ".hex") {
        pkgName = srcPath.stem().string();
    }

    fs::path dstDir = dossierProjet / "paquets_hexal" / fs::u8path(pkgName);
    if (fs::is_directory(srcPath)) {
        if (!copyPackageDir(srcPath, dstDir, message)) return false;
    } else {
        fs::create_directories(dstDir / "src", ec);
        fs::copy_file(srcPath, dstDir / "src" / "index.hex", fs::copy_options::overwrite_existing, ec);
    }

    // Record dependency in hexal.toml
    bool updated = false;
    for (auto& d : man.dependances) {
        if (d.nom == pkgName) {
            d.version = ">=" + pkgVersion;
            d.chemin = spec;
            updated = true;
            break;
        }
    }
    if (!updated) {
        man.dependances.push_back({pkgName, ">=" + pkgVersion, spec});
    }
    if (fs::exists(manifestPath)) {
        std::string err;
        man.sauvegarder(manifestPath, err);
    }

    // Write hexal.lock with SHA-256 integrity hashes
    writeLockFile(dossierProjet, man);

    message = "Paquet '" + pkgName + "' (" + pkgVersion + ") installé dans " + dstDir.string();
    return true;
}

bool PackageManager::supprimerPaquet(const fs::path& dossierProjet, const std::string& nom, std::string& message) {
    fs::path manifestPath = dossierProjet / "hexal.toml";
    HexalManifest man;
    if (fs::exists(manifestPath) && !HexalManifest::charger(manifestPath, man, message)) return false;

    std::error_code ec;
    fs::path dstDir = dossierProjet / "paquets_hexal" / fs::u8path(nom);
    bool removedDir = fs::exists(dstDir, ec) && fs::remove_all(dstDir, ec) > 0;
    size_t before = man.dependances.size();
    man.dependances.erase(std::remove_if(man.dependances.begin(), man.dependances.end(),
                                         [&](const DependanceSpec& d) { return d.nom == nom; }),
                          man.dependances.end());
    bool removedDecl = man.dependances.size() < before;
    if (!removedDir && !removedDecl) {
        message = "Paquet '" + nom + "' non trouvé dans ce projet.";
        return false;
    }
    if (fs::exists(manifestPath)) {
        std::string err;
        man.sauvegarder(manifestPath, err);
    }
    writeLockFile(dossierProjet, man);
    message = "Paquet '" + nom + "' supprimé proprement.";
    return true;
}

bool PackageManager::verifierDependances(const fs::path& dossierProjet, std::string& rapport, bool asJson) {
    fs::path manifestPath = dossierProjet / "hexal.toml";
    HexalManifest man;
    std::string err;
    if (!HexalManifest::charger(manifestPath, man, err)) {
        rapport = err;
        return false;
    }
    // Parse expected hashes from hexal.lock if present
    std::unordered_map<std::string, std::string> lockHashes;
    fs::path lockPath = dossierProjet / "hexal.lock";
    if (fs::exists(lockPath)) {
        std::ifstream lf(lockPath, std::ios::binary);
        std::string line, curNom;
        while (std::getline(lf, line)) {
            line = trimStr(line);
            if (line.rfind("nom", 0) == 0 && line.find('=') != std::string::npos) {
                curNom = unquote(line.substr(line.find('=') + 1));
            } else if (line.rfind("sha256", 0) == 0 && line.find('=') != std::string::npos && !curNom.empty()) {
                lockHashes[curNom] = unquote(line.substr(line.find('=') + 1));
            }
        }
    }

    bool allOk = true;
    std::ostringstream o;
    if (asJson) {
        o << "{\"schema_version\":\"" HEXAL_VERSION_STR "\",\"projet\":\"" << jsonEscape(man.nom) << "\",\"dependances\":[";
    } else {
        o << "=== Dépendances de " << man.nom << " (" << man.dependances.size() << ") ===\n";
    }
    for (size_t i = 0; i < man.dependances.size(); ++i) {
        const auto& dep = man.dependances[i];
        fs::path pdir = dossierProjet / "paquets_hexal" / fs::u8path(dep.nom);
        bool installed = fs::exists(pdir);
        std::string instVer = "inconnue";
        bool semverOk = true;
        if (installed && fs::exists(pdir / "hexal.toml")) {
            HexalManifest pm; std::string pe;
            if (HexalManifest::charger(pdir / "hexal.toml", pm, pe)) {
                instVer = pm.version;
                semverOk = verifierSemver(instVer, dep.version);
            }
        }
        std::string actualHash = installed ? calculerSha256Dossier(pdir) : "";
        bool hashOk = !lockHashes.count(dep.nom) || lockHashes[dep.nom].empty() || lockHashes[dep.nom] == actualHash;
        if (!installed || !semverOk || !hashOk) allOk = false;

        if (asJson) {
            if (i) o << ",";
            o << "{\"nom\":\"" << jsonEscape(dep.nom) << "\",\"contrainte\":\"" << jsonEscape(dep.version)
              << "\",\"version_installee\":\"" << jsonEscape(instVer)
              << "\",\"installe\":" << (installed ? "true" : "false")
              << ",\"semver_ok\":" << (semverOk ? "true" : "false")
              << ",\"integrite_sha256_ok\":" << (hashOk ? "true" : "false")
              << ",\"sha256\":\"" << jsonEscape(actualHash) << "\"}";
        } else {
            o << "  - " << dep.nom << " (" << dep.version << ") : "
              << (installed ? ("installé v" + instVer) : "MANQUANT")
              << " | SemVer=" << (semverOk ? "OK" : "INCOMPATIBLE")
              << " | SHA-256=" << (hashOk ? "OK" : "ALTÉRÉ") << "\n";
        }
    }
    if (asJson) o << "],\"valide\":" << (allOk ? "true" : "false") << "}";
    rapport = o.str();
    return allOk;
}

bool PackageManager::installerToutesDependances(const fs::path& dossierProjet, std::string& message) {
    fs::path manifestPath = dossierProjet / "hexal.toml";
    HexalManifest man;
    if (!HexalManifest::charger(manifestPath, man, message)) return false;
    if (man.dependances.empty()) {
        message = "Aucune dépendance déclarée dans hexal.toml.";
        return true;
    }
    int count = 0;
    for (const auto& dep : man.dependances) {
        std::string spec = dep.chemin.empty() ? dep.nom : dep.chemin;
        std::string subMsg;
        if (!installerPaquet(dossierProjet, spec, subMsg)) {
            message = "Échec pour '" + dep.nom + "' : " + subMsg;
            return false;
        }
        // Check version compatibility
        fs::path pkgToml = dossierProjet / "paquets_hexal" / dep.nom / "hexal.toml";
        if (fs::exists(pkgToml) && !dep.version.empty()) {
            HexalManifest pm;
            std::string e;
            if (HexalManifest::charger(pkgToml, pm, e) && !verifierSemver(pm.version, dep.version)) {
                message = "Version incompatible pour '" + dep.nom + "' : installée " + pm.version + ", attendue " + dep.version;
                return false;
            }
        }
        ++count;
    }
    message = std::to_string(count) + " dépendance(s) installée(s) avec succès.";
    return true;
}

} // namespace hexal
