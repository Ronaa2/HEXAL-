#pragma once

#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace hexal {

struct SourceLoc {
    std::string fichier;
    int ligne = 1;
    int colonne = 1;
    int finLigne = 1;
    int finColonne = 1;
};

enum class DiagSeverite {
    Erreur,
    Avertissement,
    Info,
    Conseil,
    Optimisation
};

enum class DiagLang {
    FR,
    EN,
    ES,
    DE
};

// Global diagnostic language (FR by default, configurable via --langue or HEXAL_LANG)
DiagLang getDiagLang();
void setDiagLang(DiagLang lang);
DiagLang parseDiagLang(const std::string& s);
std::string diagLangCode(DiagLang lang);

// JSON string escape utility shared across diagnostics, AI JSON exports, and MCP
std::string jsonEscape(const std::string& s);

// Accent-aware UTF-8 Levenshtein suggestion finder ("resultat" -> "résultat")
std::string trouverMeilleureSuggestion(const std::string& cible,
                                       const std::vector<std::string>& candidats,
                                       int maxDist = 3);

struct DiagFix {
    std::string fichier;
    int ligne = 1;
    int colDebut = 1; // 1-based UTF-8 column (inclusive)
    int colFin = 1;   // 1-based UTF-8 column (exclusive)
    std::string remplacement;
    std::string description;
    bool estSure = true;
};

struct DiagCatalogEntry {
    std::string code;
    std::string categorieFr;
    std::string categorieEn;
    std::string titreFr;
    std::string titreEn;
    std::string titreEs;
    std::string titreDe;
    std::string explicationFr;
    std::string explicationEn;
    std::string explicationEs;
    std::string explicationDe;
    std::string actionFr;
    std::string actionEn;
    std::string actionEs;
    std::string actionDe;
};

const std::vector<DiagCatalogEntry>& getDiagCatalog();
const DiagCatalogEntry* findDiagCatalogEntry(const std::string& code);

struct Diagnostic {
    DiagSeverite severite = DiagSeverite::Erreur;
    std::string code;        // ex: "E3021"
    std::string message;     // message court contextualisé
    SourceLoc loc;
    std::string conseil;     // suggestion courte / solution possible
    std::string categorie;   // ex: "Portée", "Typage", "Syntaxe", "Sécurité"
    std::string titre;       // ex: "VARIABLE INTROUVABLE"
    std::string explication; // explication pédagogique complète
    std::string exempleCorrige;
    std::string action;
    std::string docUrl;
    std::string detailsTechniques;
    std::vector<DiagFix> fixes;

    std::string formater(const std::string& source = "") const {
        return formaterLangue(source, getDiagLang());
    }
    std::string formaterLangue(const std::string& source, DiagLang lang) const;
    std::string versJson(const std::string& source = "", DiagLang lang = getDiagLang()) const;
};

struct HexalError : std::runtime_error {
    Diagnostic diag;
    explicit HexalError(Diagnostic d)
        : std::runtime_error(d.formater()), diag(std::move(d)) {}
    HexalError(const std::string& code, const std::string& msg, SourceLoc loc = {}, const std::string& conseil = "")
        : HexalError([&]() {
            Diagnostic d;
            d.severite = DiagSeverite::Erreur;
            d.code = code;
            d.message = msg;
            d.loc = std::move(loc);
            d.conseil = conseil;
            return d;
        }()) {}
};

class DiagnosticList {
public:
    void ajouter(Diagnostic d) { diags_.push_back(std::move(d)); }
    void erreur(const std::string& code, const std::string& msg, SourceLoc loc = {}, const std::string& conseil = "") {
        Diagnostic d;
        d.severite = DiagSeverite::Erreur;
        d.code = code;
        d.message = msg;
        d.loc = std::move(loc);
        d.conseil = conseil;
        diags_.push_back(std::move(d));
    }
    void avertissement(const std::string& code, const std::string& msg, SourceLoc loc = {}, const std::string& conseil = "") {
        Diagnostic d;
        d.severite = DiagSeverite::Avertissement;
        d.code = code;
        d.message = msg;
        d.loc = std::move(loc);
        d.conseil = conseil;
        diags_.push_back(std::move(d));
    }
    void conseil(const std::string& code, const std::string& msg, SourceLoc loc = {}, const std::string& suggestion = "") {
        Diagnostic d;
        d.severite = DiagSeverite::Conseil;
        d.code = code;
        d.message = msg;
        d.loc = std::move(loc);
        d.conseil = suggestion;
        diags_.push_back(std::move(d));
    }
    void optimisation(const std::string& code, const std::string& msg, SourceLoc loc = {}, const std::string& suggestion = "") {
        Diagnostic d;
        d.severite = DiagSeverite::Optimisation;
        d.code = code;
        d.message = msg;
        d.loc = std::move(loc);
        d.conseil = suggestion;
        diags_.push_back(std::move(d));
    }
    bool contientErreurs() const {
        for (const auto& d : diags_) {
            if (d.severite == DiagSeverite::Erreur) return true;
        }
        return false;
    }
    size_t nombreErreurs() const {
        size_t n = 0;
        for (const auto& d : diags_) if (d.severite == DiagSeverite::Erreur) ++n;
        return n;
    }
    size_t nombreAvertissements() const {
        size_t n = 0;
        for (const auto& d : diags_) if (d.severite == DiagSeverite::Avertissement) ++n;
        return n;
    }
    const std::vector<Diagnostic>& tous() const { return diags_; }
    std::vector<Diagnostic>& tousMut() { return diags_; }
    void vider() { diags_.clear(); }
private:
    std::vector<Diagnostic> diags_;
};

// Applies non-overlapping DiagFix patches (sorted from bottom-right to top-left) on source text.
// Returns count of applied patches and produces a unified human-readable diff preview.
int previsualiserEtAppliquerCorrections(const std::string& source,
                                        const std::vector<DiagFix>& fixes,
                                        std::string& outPatched,
                                        std::string& outDiffPreview);

} // namespace hexal
