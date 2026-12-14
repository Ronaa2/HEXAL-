#include "ai/ai_export.hpp"
#include "ai/mcp_server.hpp"
#include "ai/security_analyzer.hpp"
#include "backend/elf_emitter.hpp"
#include "backend/macho_emitter.hpp"
#include "backend/pe_linker.hpp"
#include "backend/x86_64_codegen.hpp"
#include "common/diagnostic.hpp"
#include "common/utf8.hpp"
#include "debug/dap_server.hpp"
#include "ir/ir_builder.hpp"
#include "ir/ir_opt.hpp"
#include "ir/ir_vm.hpp"
#include "lexer/lexer.hpp"
#include "lsp/lsp_server.hpp"
#include "parser/formatter.hpp"
#include "parser/parser.hpp"
#include "runtime/hx_internal.hpp"
#include "sema/modules.hpp"
#include "sema/sema.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace {

const char* HEXAL_VERSION = "3.0.0";

fs::path getHexalExePath() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(buf);
#elif defined(__APPLE__)
    uint32_t sz = 0;
    _NSGetExecutablePath(nullptr, &sz);
    if (sz > 0) {
        std::string buf(sz, '\0');
        if (_NSGetExecutablePath(buf.data(), &sz) == 0) {
            std::error_code ec;
            auto p = fs::weakly_canonical(fs::path(buf.c_str()), ec);
            return ec ? fs::path(buf.c_str()) : p;
        }
    }
    return fs::current_path() / "hexal";
#else
    std::error_code ec;
    auto p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::current_path() / "hexal" : p;
#endif
}

fs::path getHexalExeDir() { return getHexalExePath().parent_path(); }

std::string pluginFileName(const std::string& base) {
#ifdef _WIN32
    return base + ".dll";
#elif defined(__APPLE__)
    return "lib" + base + ".dylib";
#else
    return "lib" + base + ".so";
#endif
}

const char* currentPlatformName() {
#ifdef _WIN32
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(__linux__)
    return "Linux";
#else
    return "POSIX";
#endif
}

const char* currentArchName() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#else
    return "inconnu";
#endif
}

std::vector<fs::path> findAllHexalInPath() {
    std::vector<fs::path> found;
    const char* penv = std::getenv("PATH");
    if (!penv || !*penv) return found;
    std::string ps(penv);
#ifdef _WIN32
    const char sep = ';';
    const char* binName = "hexal.exe";
#else
    const char sep = ':';
    const char* binName = "hexal";
#endif
    std::unordered_set<std::string> seen;
    std::error_code ec;
    size_t start = 0;
    while (start <= ps.size()) {
        size_t pos = ps.find(sep, start);
        std::string dir = (pos == std::string::npos) ? ps.substr(start) : ps.substr(start, pos - start);
        if (!dir.empty()) {
            fs::path cand = fs::u8path(dir) / binName;
            if (fs::is_regular_file(cand, ec)) {
                fs::path canon = fs::weakly_canonical(cand, ec);
                std::string key = hexal::utf8ToLower((ec ? cand : canon).string());
                if (seen.insert(key).second) found.push_back(ec ? cand : canon);
            }
        }
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return found;
}

bool contientJokers(const std::string& s) {
    return s.find('*') != std::string::npos || s.find('?') != std::string::npos;
}

void afficherErreurJokers(const std::string& arg) {
    std::string clean;
    for (char c : arg) if (c != '*' && c != '?') clean.push_back(c);
    if (clean.empty() || clean == ".hex") clean = "mon_programme.hex";
    std::cerr << "ERREUR E1002 — FICHIER INTROUVABLE\n\n"
              << "Le nom « " << arg << " » contient un caractère générique (* ou ?).\n\n"
              << "HEXAL ne développe pas automatiquement les jokers\n"
              << "dans les chemins de fichiers.\n\n"
              << "Essayez :\n\n"
              << "  hexal " << clean << "\n\n"
              << "Pour exécuter plusieurs fichiers correspondant à un motif :\n\n"
              << "  hexal executer \"*.hex\"\n\n"
              << "Ou utilisez une boucle PowerShell pour traiter plusieurs fichiers :\n"
              << "  Get-ChildItem *.hex | ForEach-Object { hexal $_.FullName }\n";
}

bool correspondGlob(const std::string& pat, const std::string& str) {
    size_t pi = 0, si = 0, star = std::string::npos, match = 0;
    while (si < str.size()) {
        if (pi < pat.size() && (pat[pi] == '?' || pat[pi] == str[si])) {
            ++pi; ++si;
        } else if (pi < pat.size() && pat[pi] == '*') {
            star = pi++;
            match = si;
        } else if (star != std::string::npos) {
            pi = star + 1;
            si = ++match;
        } else {
            return false;
        }
    }
    while (pi < pat.size() && pat[pi] == '*') ++pi;
    return pi == pat.size();
}

void afficherAide() {
    std::cout <<
        "HEXAL " << HEXAL_VERSION << " — The Intelligent Native Development Ecosystem (x86-64 + Qt 6 + 3D + IA/MCP)\n\n"
        "Exécution directe :\n"
        "  hexal <fichier.hex> [args...]                    Exécuter directement un programme HEXAL\n"
        "  hexal executer \"<motif.hex>\" [args...]           Exécuter tous les fichiers .hex correspondant à un motif (*, ?)\n\n"
        "Commandes principales :\n"
        "  hexal lancer <fichier.hex> [-- args...]          Exécuter un programme HEXAL (VM IR)\n"
        "  hexal verifier <fichier.hex>                     Analyser la syntaxe, les modules et les types\n"
        "  hexal compiler <fichier.hex> [options]           Compiler en exécutable natif autonome (sans C++)\n"
        "  hexal construire [--debug|--release]             Construire le projet défini par hexal.toml\n"
        "  hexal publier [--cible ...] [--format dossier|zip] [--sans-qt] [--certificat <pfx>]\n"
        "                                                   Empaqueter une application distribuable intelligente + SHA-256\n"
        "  hexal verifier-integrite <dossier_dist>          Vérifier l'intégrité SHA-256 d'un manifeste de distribution\n"
        "  hexal nouveau <nom> [--modele <modele>]          Créer un nouveau projet HEXAL\n"
        "      Modèles : console, widgets, quick, bibliotheque, api, serveur, multiplateforme\n"
        "  hexal tester [dossier_ou_fichier]                Exécuter la suite de tests HEXAL\n"
        "  hexal formater <fichier.hex> [--verifier]        Formater automatiquement un fichier source\n"
        "  hexal corriger <fichier.hex> [--appliquer] [--oui] Prévisualiser et appliquer des corrections sûres\n"
        "  hexal diagnostic [--format json]                 Vérifier l'installation, les DLL, Qt 6, 3D, PATH et outils\n\n"
        "Outils IA, Analyse & Sécurité (machine-readable) :\n"
        "  hexal analyser <fichier.hex> [--format json]     Analyse complète (AST, types, diagnostics, sécurité)\n"
        "  hexal ast <fichier.hex> [--format json]          Exporter l'arbre syntaxique (AST) structuré\n"
        "  hexal types <fichier.hex> [--format json]        Exporter les symboles et types résolus\n"
        "  hexal diagnostics <fichier.hex> [--format json]  Exporter les diagnostics détaillés et correctifs\n"
        "  hexal documentation [--module <m>] [--format json] Exporter la référence des 28 modules et erreurs\n"
        "  hexal securite analyser [cible] [--format json]  Auditer les vulnérabilités courantes (SEC001..SEC007)\n"
        "  hexal mcp [--racine <dir>] [--lecture-seule] [--sans-execution]\n"
        "                                                   Lancer le serveur MCP officiel sécurisé (JSON-RPC 2.0)\n\n"
        "Gestion des paquets et environnement :\n"
        "  hexal dependances [--format json]                Vérifier versions SemVer et empreintes SHA-256 (hexal.lock)\n"
        "  hexal installer [paquet_ou_chemin]               Installer un paquet ou toutes les dépendances\n"
        "  hexal supprimer <paquet>                         Supprimer proprement un paquet du projet\n"
        "  hexal mettre-a-jour                              Mettre à jour les dépendances et vérifier l'environnement\n"
        "  hexal nettoyer                                   Supprimer dist/, build_hexal/ et .hexal_cache/\n"
        "  hexal lsp / hexal dap                            Serveurs LSP et débogueur DAP (Visual Studio Code)\n"
        "  hexal version [--detail] / hexal aide            Afficher la version détaillée ou cette aide\n\n"
        "Options globales et de compilation :\n"
        "  --langue <fr|en|es|de>  Langue des diagnostics (défaut : fr, ou variable HEXAL_LANG)\n"
        "  -o <sortie>             Chemin de l'exécutable de sortie\n"
        "  --debug / -O0           Mode débogage (sans optimisations IR)\n"
        "  --release / -O2         Mode production (CSE, DCE, inlining, par défaut)\n"
        "  --sans-cache            Ignorer le cache incrémental (.hexal_cache/)\n"
        "  --cible <cible>         windows-x64 (défaut), linux-x64 (ELF64), macos-x64 (Mach-O 64)\n"
        "  --emettre-ir / --emettre-asm\n";
}

bool chargerEtVerifier(const fs::path& entree, std::vector<hexal::LoadedModule>& mods,
                       hexal::SemaResult& semaRes, bool afficherWarnings = false, bool silencieux = false) {
    hexal::DiagnosticList loadDiags;
    hexal::ModuleResolver resolver;
    if (!resolver.chargerGraphe(entree, mods, loadDiags) || loadDiags.contientErreurs()) {
        if (!silencieux) {
            std::unordered_map<std::string, std::string> sources;
            for (const auto& m : mods) sources[m.chemin] = m.source;
            for (const auto& d : loadDiags.tous()) {
                std::string src = sources.count(d.loc.fichier) ? sources[d.loc.fichier] : "";
                if (src.empty() && fs::exists(d.loc.fichier)) {
                    std::ifstream f(d.loc.fichier, std::ios::binary);
                    std::ostringstream ss; ss << f.rdbuf(); src = ss.str();
                }
                std::cerr << d.formater(src) << "\n";
            }
        }
        return false;
    }

    hexal::SemanticAnalyzer sema;
    semaRes = sema.analyserModules(mods);
    if (!silencieux) {
        std::unordered_map<std::string, std::string> sources;
        for (const auto& m : mods) sources[m.chemin] = m.source;
        for (const auto& d : semaRes.diags.tous()) {
            if (d.severite == hexal::DiagSeverite::Erreur || afficherWarnings) {
                std::string src = sources.count(d.loc.fichier) ? sources[d.loc.fichier] : "";
                std::cerr << d.formater(src) << "\n";
            }
        }
    }
    return !semaRes.diags.contientErreurs();
}

struct UsageDeps {
    bool needQt = false;
    bool usesQml = false;
    bool need3D = false;
    std::vector<std::string> stdModules;
};

UsageDeps detecterDependancesModules(const std::vector<hexal::LoadedModule>& mods) {
    static const std::unordered_set<std::string> qtMods = {
        "interface", "fenetres", "notifications", "images", "graphique", "base_de_donnees"
    };
    UsageDeps u;
    std::unordered_set<std::string> seen;
    for (const auto& lm : mods) {
        if (lm.source.find("creer_vue_qml") != std::string::npos || lm.source.find("widget_qml") != std::string::npos) {
            u.usesQml = true;
            u.needQt = true;
        }
        for (const auto& st : lm.ast.instructions) {
            if (auto imp = std::dynamic_pointer_cast<hexal::ImporterStmt>(st)) {
                if (hexal::ModuleResolver::estModuleStandard(imp->module) && seen.insert(imp->module).second) {
                    u.stdModules.push_back(imp->module);
                }
                if (qtMods.count(imp->module)) u.needQt = true;
                if (imp->module == "graphique3d") u.need3D = true;
            }
        }
    }
    return u;
}

std::string computeCompileCacheKey(const std::vector<hexal::LoadedModule>& mods,
                                   const std::string& cible, int optLevel, bool debugMode) {
    std::ostringstream acc;
    acc << "HEXAL:" << HEXAL_VERSION << "|cible:" << cible << "|opt:" << optLevel << "|dbg:" << (debugMode ? 1 : 0) << "\n";
    for (const auto& m : mods) {
        acc << m.nom << "|" << m.source.size() << "|" << m.source << "\n";
    }
    std::string data = acc.str();
    return hx_sha256_hex(reinterpret_cast<const uint8_t*>(data.data()), data.size());
}

int lancerFichier(const fs::path& entree, const std::vector<std::string>& extraArgs) {
    if (entree.extension() != ".hex") {
        std::cerr << "Erreur HEXAL : les programmes HEXAL doivent utiliser l'extension '.hex'.\n";
        return 1;
    }
    std::vector<std::string> progArgs;
    progArgs.push_back(entree.string());
    for (const auto& a : extraArgs) progArgs.push_back(a);

    std::vector<hexal::LoadedModule> mods;
    hexal::SemaResult semaRes;
    if (!chargerEtVerifier(entree, mods, semaRes)) return 1;
    hexal::IRBuilder builder;
    hexal::IRModule ir = builder.construire(mods);
    hexal::optimiserIR(ir, 2);
    hexal::IRVirtualMachine vm(ir);
    return vm.executer(progArgs);
}

int compilerFichier(const fs::path& entree, fs::path sortie, bool debugMode, int optLevel,
                    const std::string& cible, bool emitIr, bool emitAsm,
                    bool useCache = true, UsageDeps* outUsage = nullptr) {
    if (entree.extension() != ".hex") {
        std::cerr << "Erreur HEXAL : le fichier source doit avoir l'extension '.hex'.\n";
        return 1;
    }

    auto t0 = std::chrono::steady_clock::now();

    std::vector<hexal::LoadedModule> mods;
    hexal::SemaResult semaRes;
    if (!chargerEtVerifier(entree, mods, semaRes)) return 1;

    UsageDeps usage = detecterDependancesModules(mods);
    if (outUsage) *outUsage = usage;

    if (sortie.empty()) {
        sortie = entree;
        if (cible == "windows-x64") sortie.replace_extension(".exe");
        else if (cible == "linux-x64") sortie.replace_extension(".elf");
        else if (cible == "macos-x64") sortie.replace_extension(".macho");
        else sortie.replace_extension(".bin");
    }

    // Incremental compilation cache (.hexal_cache/)
    std::string cacheKey;
    fs::path cacheFile;
    if (useCache && !emitIr && !emitAsm) {
        cacheKey = computeCompileCacheKey(mods, cible, optLevel, debugMode);
        fs::path cacheDir = entree.parent_path().empty() ? fs::path(".hexal_cache") : (entree.parent_path() / ".hexal_cache");
        std::string ext = (cible == "windows-x64") ? ".exe" : (cible == "linux-x64" ? ".elf" : ".macho");
        cacheFile = cacheDir / (cacheKey + ext);
        std::error_code ec;
        if (fs::is_regular_file(cacheFile, ec)) {
            if (!sortie.parent_path().empty()) fs::create_directories(sortie.parent_path(), ec);
            if (fs::copy_file(cacheFile, sortie, fs::copy_options::overwrite_existing, ec)) {
                auto t1 = std::chrono::steady_clock::now();
                auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
                std::cout << "Exécutable natif restauré depuis le cache incrémental : " << sortie.string()
                          << " (cache SHA-256 " << cacheKey.substr(0, 12) << ", " << ms << " ms)\n";
                return 0;
            }
        }
    }

    hexal::IRBuilder builder;
    hexal::IRModule ir = builder.construire(mods);
    hexal::OptStats optStats = hexal::optimiserIR(ir, optLevel);

    if (emitIr) {
        std::cout << ir.dump() << "\n";
    }

    hexal::TargetABI abi = (cible == "windows-x64") ? hexal::TargetABI::WindowsX64 : hexal::TargetABI::SysV_AMD64;
    hexal::X86_64CodeGen codegen(abi, emitAsm);
    hexal::CompiledNativeUnit unit = codegen.compiler(ir);

    if (emitAsm) {
        std::cout << "; === Code machine x86-64 généré par HEXAL 3.0 ===\n" << unit.asmListing << "\n";
    }

    int totalOpts = optStats.foldedConstants + optStats.simplifiedOps + optStats.removedDeadInsts +
                    optStats.removedUnreachable + optStats.propagatedCopies + optStats.inlinedCalls +
                    optStats.eliminatedCSE;

    auto saveToCache = [&]() {
        if (!cacheFile.empty()) {
            std::error_code ec;
            fs::create_directories(cacheFile.parent_path(), ec);
            fs::copy_file(sortie, cacheFile, fs::copy_options::overwrite_existing, ec);
        }
    };

    if (cible == "windows-x64") {
        hexal::PeLinkOptions opts;
        opts.debugMode = debugMode;
        auto linkRes = hexal::PeLinker::lierWindowsPE(unit, sortie, opts);
        if (!linkRes.ok) {
            std::cerr << "Erreur d'édition de liens PE : " << linkRes.erreur << "\n";
            return 1;
        }
        saveToCache();
        auto t1 = std::chrono::steady_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
        std::cout << "Exécutable natif Windows PE x86-64 généré : " << sortie.string()
                  << " (" << unit.code.size() << " octets de code machine, "
                  << totalOpts << " optimisations IR, " << ms << " ms)\n";
        return 0;
    }
    if (cible == "linux-x64") {
        std::string err;
        if (!hexal::ElfEmitter::emettreELF64(unit, sortie, err)) {
            std::cerr << "Erreur ELF64 : " << err << "\n";
            return 1;
        }
        saveToCache();
        std::cout << "Binaire natif Linux ELF64 x86-64 généré : " << sortie.string()
                  << " (" << unit.code.size() << " octets de code machine)\n";
        return 0;
    }
    if (cible == "macos-x64") {
        std::string err;
        if (!hexal::MachOEmitter::emettreMachO64(unit, sortie, err)) {
            std::cerr << "Erreur Mach-O 64 : " << err << "\n";
            return 1;
        }
        saveToCache();
        std::cout << "Binaire natif macOS Mach-O 64 x86-64 généré : " << sortie.string()
                  << " (" << unit.code.size() << " octets de code machine)\n";
        return 0;
    }
    std::cerr << "Erreur HEXAL : cible inconnue '" << cible << "' (valeurs : windows-x64, linux-x64, macos-x64).\n";
    return 1;
}

void copyDirRecursive(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    if (!fs::is_directory(src, ec)) return;
    fs::create_directories(dst, ec);
    for (const auto& entry : fs::recursive_directory_iterator(src, ec)) {
        auto rel = fs::relative(entry.path(), src, ec);
        if (rel.empty()) continue;
        fs::path target = dst / rel;
        if (entry.is_directory()) fs::create_directories(target, ec);
        else if (entry.is_regular_file()) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, ec);
        }
    }
}

bool findPluginDll(const std::string& dllName, const fs::path& root, fs::path& outPath) {
    fs::path exeDir = getHexalExeDir();
    std::vector<fs::path> cands = {
        exeDir / dllName,
        exeDir / "qt" / dllName,
        exeDir / "build" / "Release" / dllName,
        exeDir / "build" / dllName,
        exeDir.parent_path() / "lib" / dllName,
        exeDir.parent_path() / "lib" / "hexal" / dllName,
        exeDir.parent_path() / "Frameworks" / dllName,
        root / dllName,
        root / "build" / dllName
    };
    if (const char* hh = std::getenv("HEXAL_HOME")) {
        cands.push_back(fs::u8path(hh) / dllName);
        cands.push_back(fs::u8path(hh) / "lib" / dllName);
    }
    std::error_code ec;
    for (const auto& c : cands) {
        if (fs::is_regular_file(c, ec)) { outPath = c; return true; }
    }
    return false;
}

int publierProjet(const std::string& cible, const std::string& format, bool skipQtDeploy, const std::string& certPfx) {
    fs::path root = fs::current_path();
    fs::path tomlPath = root / "hexal.toml";
    hexal::HexalManifest man;
    std::string err;
    if (!hexal::HexalManifest::charger(tomlPath, man, err)) {
        std::cerr << "Erreur HEXAL : " << err << "\n";
        return 1;
    }

    fs::path entree = root / fs::u8path(man.pointEntree);
    fs::path pkgDir = root / "dist" / man.nom;
    std::error_code ec;
    fs::remove_all(pkgDir, ec);
    fs::create_directories(pkgDir, ec);
    std::string ext = (cible == "windows-x64") ? ".exe" : (cible == "linux-x64" ? ".elf" : ".macho");
    fs::path exeOut = pkgDir / (man.nom + ext);

    UsageDeps usage;
    int rc = compilerFichier(entree, exeOut, false, 2, cible, false, false, false, &usage);
    if (rc != 0) return rc;

    if (fs::is_directory(root / "ressources", ec)) {
        copyDirRecursive(root / "ressources", pkgDir / "ressources");
    }

    bool needsAnyQt = (usage.needQt || usage.need3D);
    std::vector<fs::path> deployTargets;
    if (cible == "windows-x64") {
        if (usage.needQt) {
            fs::path srcDll;
            if (findPluginDll("hexal_qt6.dll", root, srcDll)) {
                fs::path dst = pkgDir / "hexal_qt6.dll";
                fs::copy_file(srcDll, dst, fs::copy_options::overwrite_existing, ec);
                if (!ec) deployTargets.push_back(dst);
            }
        }
        if (usage.need3D) {
            fs::path src3d;
            if (findPluginDll("hexal_3d.dll", root, src3d)) {
                fs::path dst = pkgDir / "hexal_3d.dll";
                fs::copy_file(src3d, dst, fs::copy_options::overwrite_existing, ec);
                if (!ec) deployTargets.push_back(dst);
            }
        }
        if (needsAnyQt && !deployTargets.empty() && !skipQtDeploy) {
            fs::path bundledQt = getHexalExeDir() / "qt";
            if (fs::is_directory(bundledQt, ec)) {
                copyDirRecursive(bundledQt, pkgDir / "qt");
                std::cout << "Dépendances Qt 6 copiées depuis l'installation HEXAL (" << bundledQt.string() << ").\n";
            } else {
                fs::path windeploy;
                auto tryQtHint = [&](const char* envName) {
                    if (!windeploy.empty()) return;
                    if (const char* qd = std::getenv(envName); qd && *qd) {
                        fs::path qbase = fs::u8path(qd);
                        if (fs::is_regular_file(qbase / "bin" / "windeployqt.exe", ec)) windeploy = qbase / "bin" / "windeployqt.exe";
                        else if (fs::is_regular_file(qbase / "windeployqt.exe", ec)) windeploy = qbase / "windeployqt.exe";
                        else if (fs::is_regular_file(qbase.parent_path().parent_path().parent_path() / "bin" / "windeployqt.exe", ec))
                            windeploy = qbase.parent_path().parent_path().parent_path() / "bin" / "windeployqt.exe";
                    }
                };
                tryQtHint("HEXAL_QT_DIR");
                tryQtHint("Qt6_DIR");
                tryQtHint("QT_ROOT_DIR");
#ifdef _WIN32
                if (windeploy.empty()) {
                    wchar_t foundWd[MAX_PATH]{};
                    if (SearchPathW(nullptr, L"windeployqt.exe", nullptr, MAX_PATH, foundWd, nullptr) > 0) {
                        windeploy = fs::path(foundWd);
                    }
                }
#endif
                if (windeploy.empty() || !fs::exists(windeploy, ec)) windeploy = fs::path("C:/Qt/6.8.3/msvc2022_64/bin/windeployqt.exe");
                if (fs::is_regular_file(windeploy, ec)) {
                    for (const auto& tgt : deployTargets) {
                        std::cout << "Déploiement minimal Qt 6 pour " << tgt.filename().string() << "...\n";
#ifdef _WIN32
                        std::wstring wcmd = L"\"" + windeploy.wstring() + L"\" --release --no-translations --no-opengl-sw --dir \"" + pkgDir.wstring() + L"\"";
                        if (usage.usesQml && fs::is_directory(root / "ressources", ec)) {
                            wcmd += L" --qmldir \"" + (root / "ressources").wstring() + L"\"";
                        }
                        wcmd += L" \"" + tgt.wstring() + L"\"";
                        STARTUPINFOW si{}; si.cb = sizeof(si);
                        PROCESS_INFORMATION pi{};
                        DWORD wrc = 1;
                        if (CreateProcessW(windeploy.wstring().c_str(), wcmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                            WaitForSingleObject(pi.hProcess, 120000);
                            GetExitCodeProcess(pi.hProcess, &wrc);
                            CloseHandle(pi.hThread);
                            CloseHandle(pi.hProcess);
                        }
                        if (wrc != 0) std::cerr << "Avertissement : windeployqt a renvoyé " << wrc << ".\n";
#else
                        std::string cmd = "\"" + windeploy.string() + "\" --release --no-translations --no-opengl-sw --dir \"" + pkgDir.string() + "\" \"" + tgt.string() + "\"";
                        int wrc = std::system(cmd.c_str());
                        if (wrc != 0) std::cerr << "Avertissement : windeployqt a renvoyé " << wrc << ".\n";
#endif
                    }
                    // Also bundle qoffscreen.dll so published apps run in headless/CI offscreen mode too
                    fs::path offscreenSrc = windeploy.parent_path().parent_path() / "plugins" / "platforms" / "qoffscreen.dll";
                    if (fs::is_regular_file(offscreenSrc, ec)) {
                        fs::create_directories(pkgDir / "platforms", ec);
                        fs::copy_file(offscreenSrc, pkgDir / "platforms" / "qoffscreen.dll",
                                      fs::copy_options::overwrite_existing, ec);
                    }
                } else {
                    std::cerr << "Avertissement : windeployqt.exe introuvable (HEXAL_QT_DIR / Qt6_DIR / PATH). Les DLL Qt 6 n'ont pas été copiées.\n";
                }
            }
        }
    }

    // Optional real Authenticode signing ONLY when a certificate is explicitly provided
    bool signedOk = false;
    if (!certPfx.empty() && cible == "windows-x64") {
        std::string scmd = "signtool sign /f \"" + certPfx + "\" /fd SHA256 \"" + exeOut.string() + "\"";
        signedOk = (std::system(scmd.c_str()) == 0);
        if (!signedOk) std::cerr << "Avertissement : la signature Authenticode a échoué (signtool ou certificat indisponible).\n";
    }

    std::string appKind = usage.need3D ? (usage.needQt ? "Graphique Qt 6 + 3D OpenGL" : "Application 3D OpenGL")
                                       : (usage.needQt ? "Application graphique Qt 6" : "Application console autonome (0 DLL)");
    {
        std::ofstream readme(pkgDir / "LISEZMOI_DISTRIBUTION.txt", std::ios::binary);
        readme << "Application HEXAL 3.0.0 : " << man.nom << " v" << man.version << "\n"
               << "Profil détecté : " << appKind << "\n"
               << "Cible : " << cible << "\n"
               << "Signé numériquement : " << (signedOk ? "oui" : "non (aucun certificat configuré)") << "\n"
               << "Exécutable : " << man.nom << ext << "\n";
    }

    // Generate manifeste_distribution.json with real SHA-256 of every distributed file!
    std::vector<fs::path> allFiles;
    for (const auto& e : fs::recursive_directory_iterator(pkgDir, ec)) {
        if (e.is_regular_file(ec) && e.path().filename() != "manifeste_distribution.json") {
            allFiles.push_back(e.path());
        }
    }
    std::sort(allFiles.begin(), allFiles.end());
    {
        std::ofstream mf(pkgDir / "manifeste_distribution.json", std::ios::binary | std::ios::trunc);
        mf << "{\n"
           << "  \"schema_version\": \"3.0.0\",\n"
           << "  \"nom\": \"" << hexal::jsonEscape(man.nom) << "\",\n"
           << "  \"version\": \"" << hexal::jsonEscape(man.version) << "\",\n"
           << "  \"editeur\": \"" << hexal::jsonEscape(man.auteur.empty() ? "Non spécifié" : man.auteur) << "\",\n"
           << "  \"cible\": \"" << hexal::jsonEscape(cible) << "\",\n"
           << "  \"profil\": \"" << hexal::jsonEscape(appKind) << "\",\n"
           << "  \"qt6_embarque\": " << (usage.needQt ? "true" : "false") << ",\n"
           << "  \"moteur_3d_embarque\": " << (usage.need3D ? "true" : "false") << ",\n"
           << "  \"signe\": " << (signedOk ? "true" : "false") << ",\n"
           << "  \"fichiers\": [\n";
        for (size_t i = 0; i < allFiles.size(); ++i) {
            auto rel = fs::relative(allFiles[i], pkgDir, ec).generic_string();
            uint64_t sz = fs::file_size(allFiles[i], ec);
            std::string h = hexal::PackageManager::calculerSha256Fichier(allFiles[i]);
            mf << "    {\"chemin\": \"" << hexal::jsonEscape(rel) << "\", \"octets\": " << sz
               << ", \"sha256\": \"" << h << "\"}" << (i + 1 < allFiles.size() ? "," : "") << "\n";
        }
        mf << "  ]\n}\n";
    }

    if (format == "zip") {
        fs::path zipOut = root / "dist" / (man.nom + "-" + man.version + "-" + cible + ".zip");
        fs::remove(zipOut, ec);
#ifdef _WIN32
        std::string zcmd = "powershell -NoProfile -Command \"Compress-Archive -Path '" + pkgDir.string() +
                           "' -DestinationPath '" + zipOut.string() + "' -Force\"";
#else
        std::string zcmd = "cd \"" + pkgDir.parent_path().string() + "\" && zip -rq \"" + zipOut.string() + "\" \"" + man.nom + "\"";
#endif
        if (std::system(zcmd.c_str()) == 0 && fs::exists(zipOut, ec)) {
            std::cout << "Archive portable créée : " << zipOut.string()
                      << " (SHA-256: " << hexal::PackageManager::calculerSha256Fichier(zipOut) << ")\n";
        }
    }

    std::cout << "Distribution (" << appKind << ") prête dans : " << pkgDir.string()
              << " (" << allFiles.size() << " fichier(s) vérifiés par SHA-256)\n";
    return 0;
}

int verifierIntegriteDistribution(const fs::path& distDir) {
    fs::path mfPath = distDir / "manifeste_distribution.json";
    if (!fs::exists(mfPath)) {
        std::cerr << "Erreur : manifeste_distribution.json introuvable dans " << distDir.string() << "\n";
        return 1;
    }
    std::ifstream f(mfPath, std::ios::binary);
    std::string line;
    int checked = 0, failed = 0;
    while (std::getline(f, line)) {
        size_t cp = line.find("\"chemin\": \"");
        size_t sp = line.find("\"sha256\": \"");
        if (cp != std::string::npos && sp != std::string::npos) {
            cp += 11;
            size_t ce = line.find('"', cp);
            sp += 11;
            size_t se = line.find('"', sp);
            if (ce != std::string::npos && se != std::string::npos) {
                std::string rel = line.substr(cp, ce - cp);
                std::string expected = line.substr(sp, se - sp);
                fs::path full = distDir / fs::u8path(rel);
                std::string actual = hexal::PackageManager::calculerSha256Fichier(full);
                ++checked;
                if (actual != expected) {
                    std::cerr << "[ALTÉRÉ] " << rel << "\n";
                    ++failed;
                }
            }
        }
    }
    if (failed == 0 && checked > 0) {
        std::cout << "Intégrité SHA-256 vérifiée avec succès : " << checked << "/" << checked << " fichier(s) conformes.\n";
        return 0;
    }
    std::cerr << "Échec d'intégrité : " << failed << " fichier(s) altéré(s) ou manquant(s) sur " << checked << ".\n";
    return 1;
}

int executerDiagnostic(bool asJson) {
    fs::path exePath = getHexalExePath();
    fs::path exeDir = exePath.parent_path();
    std::error_code ec;
    fs::path qtDll, d3Dll;
    bool hasQtDll = findPluginDll(pluginFileName("hexal_qt6"), fs::current_path(), qtDll);
    bool has3dDll = findPluginDll(pluginFileName("hexal_3d"), fs::current_path(), d3Dll);
    auto allInPath = findAllHexalInPath();
    bool hasBundledQt = fs::is_directory(exeDir / "qt", ec);
    bool hasSdkQt = fs::is_directory("C:/Qt/6.8.3/msvc2022_64/bin", ec) ||
                    (std::getenv("HEXAL_QT_DIR") != nullptr && *std::getenv("HEXAL_QT_DIR") != '\0');
    bool hasVsix = fs::exists(exeDir / "vscode-hexal" / "hexal-language-3.0.0.vsix", ec) ||
                   fs::exists(exeDir / "vscode-hexal" / "hexal-language-2.0.0.vsix", ec);

    // Check if exeDir is in PATH
    bool inPath = false;
    if (const char* penv = std::getenv("PATH")) {
        std::string ps(penv);
        std::string ed = exeDir.string();
        std::string psLow = hexal::utf8ToLower(ps);
        std::string edLow = hexal::utf8ToLower(ed);
        inPath = (psLow.find(edLow) != std::string::npos);
    }

    size_t nbModules = hexal::ModuleResolver::modulesStandards().size();
    bool okGlobal = fs::exists(exePath, ec);

    if (asJson) {
        std::cout << "{"
                  << "\"schema_version\":\"3.0.0\","
                  << "\"version\":\"" << HEXAL_VERSION << "\","
                  << "\"executable\":\"" << hexal::jsonEscape(exePath.string()) << "\","
                  << "\"dans_path\":" << (inPath ? "true" : "false") << ","
                  << "\"nb_modules_standard\":" << nbModules << ","
                  << "\"moteur_qt6_present\":" << (hasQtDll ? "true" : "false") << ","
                  << "\"moteur_3d_present\":" << (has3dDll ? "true" : "false") << ","
                  << "\"qt_embarque\":" << (hasBundledQt ? "true" : "false") << ","
                  << "\"qt_sdk_detecte\":" << (hasSdkQt ? "true" : "false") << ","
                  << "\"extension_vscode_presente\":" << (hasVsix ? "true" : "false") << ","
                  << "\"sain\":" << (okGlobal ? "true" : "false")
                  << "}\n";
        return okGlobal ? 0 : 1;
    }

    std::cout << "=== DIAGNOSTIC DE L'ENVIRONNEMENT HEXAL " << HEXAL_VERSION << " ===\n"
              << "  Exécutable           : " << exePath.string() << "\n"
              << "  Présent dans le PATH : " << (inPath ? "OUI" : "NON (utilisez HEXAL-3.0.0-Setup.exe ou ajoutez le dossier au PATH)") << "\n"
              << "  Backend natif        : x86-64 indépendant (Windows PE32+, Linux ELF64, macOS Mach-O 64, sans C++)\n"
              << "  Modules standard     : " << nbModules << " modules (console, réseau, REST, auth, XML, IA, Qt 6, 3D)\n"
              << "  Moteur graphique Qt6 : " << (hasQtDll ? ("PRÊT (" + qtDll.string() + ")") : "ABSENT (mode console uniquement)") << "\n"
              << "  Moteur 3D (OpenGL)   : " << (has3dDll ? ("PRÊT (" + d3Dll.string() + ")") : "ABSENT (facultatif)") << "\n"
              << "  Runtime Qt embarqué  : " << (hasBundledQt ? "OUI (dossier qt/ autonome)" : (hasSdkQt ? "SDK Qt 6 détecté" : "NON détecté")) << "\n"
              << "  Extension VS Code    : " << (hasVsix ? "PRÊTE (vscode-hexal)" : "Non trouvée localement") << "\n"
              << "  Serveurs IDE/IA      : LSP (`hexal lsp`), DAP (`hexal dap`), MCP (`hexal mcp`)\n"
              << "  Statut global        : " << (okGlobal ? "OPÉRATIONNEL" : "INCOMPLET") << "\n";
    if (allInPath.size() > 1) {
        std::cout << "\n  [AVERTISSEMENT PATH] Plusieurs exécutables HEXAL détectés dans le PATH :\n";
        for (size_t i = 0; i < allInPath.size(); ++i) {
            std::cout << "    " << (i + 1) << ". " << allInPath[i].string() << "\n";
        }
        std::cout << "  Conseil : exécutez `where.exe hexal` (Windows) ou `which -a hexal` (Unix) et supprimez les anciennes installations.\n";
    }
    return okGlobal ? 0 : 1;
}

int executerCorriger(const fs::path& fichier, bool appliquer, bool ouiForce) {
    std::ifstream in(fichier, std::ios::binary);
    if (!in) { std::cerr << "Erreur HEXAL : impossible d'ouvrir '" << fichier.string() << "'.\n"; return 1; }
    std::ostringstream ss; ss << in.rdbuf();
    std::string source = ss.str();
    in.close();

    std::vector<hexal::LoadedModule> mods;
    hexal::SemaResult semaRes;
    chargerEtVerifier(fichier, mods, semaRes, false, true);

    std::vector<hexal::DiagFix> fixes;
    std::error_code ec;
    fs::path canonTarget = fs::weakly_canonical(fichier, ec);
    for (const auto& d : semaRes.diags.tous()) {
        for (const auto& f : d.fixes) {
            fs::path fp = fs::weakly_canonical(fs::u8path(f.fichier), ec);
            if (fp == canonTarget || f.fichier == fichier.string()) {
                fixes.push_back(f);
            }
        }
    }

    if (fixes.empty()) {
        std::cout << "Aucune correction automatique proposée pour " << fichier.string() << ".\n";
        return 0;
    }

    std::string patched, diffPreview;
    int nb = hexal::previsualiserEtAppliquerCorrections(source, fixes, patched, diffPreview);
    if (nb == 0) {
        std::cout << "Aucune modification applicable.\n";
        return 0;
    }

    std::cout << "=== CORRECTIONS PROPOSÉES POUR " << fichier.string() << " (" << nb << ") ===\n";
    for (const auto& f : fixes) {
        std::cout << "  • Ligne " << f.ligne << " : " << f.description
                  << (f.estSure ? " [sûre]" : " [vérification recommandée]") << "\n";
    }
    std::cout << "\nAperçu des modifications :\n" << diffPreview << "\n";

    if (!appliquer) {
        std::cout << "Mode aperçu uniquement (aucun fichier modifié). Relancez avec `--appliquer` pour appliquer.\n";
        return 0;
    }
    if (!ouiForce) {
        std::cout << "Appliquer ces modifications ? [o/N] : " << std::flush;
        std::string rep;
        std::getline(std::cin, rep);
        if (rep.empty() || (rep[0] != 'o' && rep[0] != 'O' && rep[0] != 'y' && rep[0] != 'Y')) {
            std::cout << "Opération annulée : le fichier n'a pas été modifié.\n";
            return 0;
        }
    }
    std::ofstream out(fichier, std::ios::binary | std::ios::trunc);
    out << patched;
    std::cout << nb << " correction(s) appliquée(s) dans " << fichier.string() << ".\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    hexal::initConsoleUtf8();

    // Pre-scan global --langue flag so every command respects chosen language
    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        std::string a = argv[i];
        if ((a == "--langue" || a == "--lang") && i + 1 < argc) {
            hexal::setDiagLang(hexal::parseDiagLang(argv[++i]));
            continue;
        }
        args.push_back(std::move(a));
    }

    try {
        if (args.size() < 2) {
            afficherAide();
            return 0;
        }
        const std::string& cmd = args[1];

        if (cmd == "aide" || cmd == "--aide" || cmd == "-h" || cmd == "help") {
            afficherAide();
            return 0;
        }
        if (cmd == "version" || cmd == "--version" || cmd == "-v") {
            fs::path qtDll, d3Dll;
            bool hasQt = findPluginDll(pluginFileName("hexal_qt6"), fs::current_path(), qtDll);
            bool has3d = findPluginDll(pluginFileName("hexal_3d"), fs::current_path(), d3Dll);
            bool detail = false;
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--detail" || args[i] == "-d" || args[i] == "--details") detail = true;
            }
            if (!detail) {
                std::cout << "HEXAL " << HEXAL_VERSION
                          << " (backend natif x86-64 indépendant, Windows PE32+ / ELF64 / Mach-O 64, "
                          << (hasQt ? "Qt 6 prêt" : "console")
                          << (has3d ? ", 3D OpenGL prêt" : "")
                          << ", AI/MCP)\n";
                return 0;
            }
            const auto& mods = hexal::ModuleResolver::modulesStandards();
            auto allPath = findAllHexalInPath();
            std::cout << "=== HEXAL " << HEXAL_VERSION << " — INFORMATIONS DÉTAILLÉES ===\n"
                      << "  Compilateur             : HEXAL " << HEXAL_VERSION << " (backend natif x86-64 indépendant, sans C++)\n"
                      << "  Runtime                 : HEXAL ARC Runtime " << HEXAL_VERSION << " (ABI extensions v200)\n"
                      << "  Bibliothèque standard   : " << HEXAL_VERSION << " (" << mods.size() << " modules)\n"
                      << "  Extension Qt 6          : " << (hasQt ? ("PRÊTE (" + qtDll.string() + ")") : "ABSENTE") << "\n"
                      << "  Extension 3D (OpenGL)   : " << (has3d ? ("PRÊTE (" + d3Dll.string() + ")") : "ABSENTE") << "\n"
                      << "  Plateforme              : " << currentPlatformName() << "\n"
                      << "  Architecture            : " << currentArchName() << "\n"
                      << "  Répertoire installation : " << getHexalExeDir().string() << "\n"
                      << "  Modules disponibles     : ";
            for (size_t i = 0; i < mods.size(); ++i) {
                if (i) std::cout << ", ";
                std::cout << mods[i];
            }
            std::cout << "\n";
            if (allPath.size() > 1) {
                std::cout << "  Avertissement PATH      : " << allPath.size() << " installations détectées dans le PATH :\n";
                for (const auto& p : allPath) std::cout << "    - " << p.string() << "\n";
            }
            return 0;
        }
        if (cmd == "lsp") return hexal::runLspServer();
        if (cmd == "dap") return hexal::runDapServer();
        if (cmd == "mcp") {
            hexal::McpPermissions perms;
            perms.racine = fs::current_path();
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--racine" && i + 1 < args.size()) perms.racine = fs::u8path(args[++i]);
                else if (args[i] == "--lecture-seule") perms.lectureSeule = true;
                else if (args[i] == "--sans-execution") perms.autoriserExecution = false;
                else if (args[i] == "--timeout" && i + 1 < args.size()) perms.timeoutMs = std::stoi(args[++i]);
            }
            return hexal::runMcpServer(perms, getHexalExePath());
        }
        if (cmd == "diagnostic") {
            bool asJson = false;
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--format" && i + 1 < args.size() && args[i + 1] == "json") asJson = true;
                else if (args[i] == "--json") asJson = true;
            }
            return executerDiagnostic(asJson);
        }

        // Explicit wildcard detection when user passes `hexal mon_programme.hex*`
        if (contientJokers(cmd)) {
            afficherErreurJokers(cmd);
            return 1;
        }

        // Dedicated glob execution command: `hexal executer "*.hex" [args...]`
        if (cmd == "executer") {
            if (args.size() < 3) {
                std::cerr << "Utilisation : hexal executer \"<motif.hex>\" [args...]\n";
                return 1;
            }
            std::string patternArg = args[2];
            std::vector<std::string> extra;
            for (size_t i = 3; i < args.size(); ++i) {
                if (args[i] == "--") continue;
                extra.push_back(args[i]);
            }
            fs::path patPath = fs::u8path(patternArg);
            fs::path dir = patPath.has_parent_path() ? patPath.parent_path() : fs::current_path();
            std::string filePat = patPath.filename().string();
            std::vector<fs::path> matched;
            std::error_code ec;
            if (!contientJokers(patternArg) && fs::is_regular_file(patPath, ec)) {
                matched.push_back(patPath);
            } else if (fs::is_directory(dir, ec)) {
                for (const auto& e : fs::directory_iterator(dir, ec)) {
                    if (!e.is_regular_file(ec)) continue;
                    std::string fn = e.path().filename().string();
                    if (correspondGlob(filePat, fn) && e.path().extension() == ".hex") {
                        matched.push_back(e.path());
                    }
                }
            }
            std::sort(matched.begin(), matched.end());
            if (matched.empty()) {
                std::cerr << "ERREUR E1002 — FICHIER INTROUVABLE\nAucun fichier .hex ne correspond au motif « "
                          << patternArg << " ».\n";
                return 1;
            }
            int okCnt = 0, failCnt = 0;
            for (const auto& f : matched) {
                std::cout << "[HEXAL] Exécution : " << f.string() << "\n";
                if (lancerFichier(f, extra) == 0) ++okCnt;
                else ++failCnt;
            }
            std::cout << "Bilan `hexal executer` : " << okCnt << " réussi(s), " << failCnt << " échec(s).\n";
            return failCnt == 0 ? 0 : 1;
        }

        // Ergonomic shorthand: `hexal main.hex [args...]`
        {
            fs::path maybeHex = fs::u8path(cmd);
            if (maybeHex.extension() == ".hex") {
                std::error_code ec;
                if (!fs::is_regular_file(maybeHex, ec)) {
                    std::cerr << "ERREUR E1002 — FICHIER INTROUVABLE\nLe fichier « " << cmd
                              << " » est introuvable.\nVérifiez le chemin ou listez le dossier courant.\n";
                    return 1;
                }
                std::vector<std::string> extra;
                for (size_t i = 2; i < args.size(); ++i) {
                    if (args[i] == "--") continue;
                    extra.push_back(args[i]);
                }
                return lancerFichier(maybeHex, extra);
            }
        }

        if (cmd == "corriger") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal corriger <fichier.hex> [--appliquer] [--oui]\n"; return 1; }
            bool apply = false, yes = false;
            for (size_t i = 3; i < args.size(); ++i) {
                if (args[i] == "--appliquer") apply = true;
                else if (args[i] == "--oui" || args[i] == "-y") yes = true;
            }
            return executerCorriger(fs::u8path(args[2]), apply, yes);
        }

        // AI-Native Machine-Readable Inspection Commands: analyser, ast, types, diagnostics, documentation
        if (cmd == "documentation" || cmd == "doc") {
            std::string modFilter;
            bool asJson = true;
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--module" && i + 1 < args.size()) modFilter = args[++i];
                else if (args[i] == "--format" && i + 1 < args.size()) asJson = (args[++i] == "json");
            }
            if (asJson) {
                std::cout << hexal::exporterDocumentationJson(modFilter) << "\n";
            } else {
                const auto& sigs = hexal::getStdlibSignatures();
                for (const auto& mname : hexal::ModuleResolver::modulesStandards()) {
                    if (!modFilter.empty() && modFilter != mname) continue;
                    std::cout << "Module `" << mname << "` :\n";
                    if (sigs.count(mname)) {
                        for (const auto& s : sigs.at(mname)) {
                            std::cout << "  - " << s.nom << " : " << s.doc << "\n";
                        }
                    }
                }
            }
            return 0;
        }
        if (cmd == "ast" || cmd == "types" || cmd == "diagnostics" || cmd == "analyser") {
            if (args.size() < 3) {
                std::cerr << "Utilisation : hexal " << cmd << " <fichier.hex> [--format json]\n";
                return 1;
            }
            fs::path fp = fs::u8path(args[2]);
            std::vector<hexal::LoadedModule> mods;
            hexal::DiagnosticList ld;
            hexal::ModuleResolver resolver;
            bool okLoad = resolver.chargerGraphe(fp, mods, ld);
            std::unordered_map<std::string, std::string> sources;
            for (const auto& m : mods) sources[m.chemin] = m.source;
            if (sources.empty() && fs::exists(fp)) {
                std::ifstream f(fp, std::ios::binary); std::ostringstream ss; ss << f.rdbuf();
                sources[fp.string()] = ss.str();
            }
            if (!okLoad || ld.contientErreurs()) {
                std::cout << hexal::exporterDiagnosticsJson(ld, sources) << "\n";
                return 1;
            }
            if (cmd == "ast") {
                std::cout << hexal::exporterAstJson(mods.back().ast) << "\n";
                return 0;
            }
            hexal::SemanticAnalyzer sema;
            hexal::SemaResult sr = sema.analyserModules(mods);
            if (cmd == "types") {
                std::cout << hexal::exporterTypesJson(sr) << "\n";
                return sr.diags.contientErreurs() ? 1 : 0;
            }
            if (cmd == "diagnostics") {
                std::cout << hexal::exporterDiagnosticsJson(sr.diags, sources) << "\n";
                return sr.diags.contientErreurs() ? 1 : 0;
            }
            // cmd == "analyser"
            hexal::SecurityReport sec = hexal::analyserSecurite(mods);
            std::cout << hexal::exporterAnalyseCompleteJson(mods, sr, sec, sources) << "\n";
            return sr.diags.contientErreurs() ? 1 : 0;
        }

        if (cmd == "securite") {
            if (args.size() < 3 || args[2] != "analyser") {
                std::cerr << "Utilisation : hexal securite analyser [fichier_ou_dossier] [--format json]\n";
                return 1;
            }
            fs::path target = fs::current_path();
            bool asJson = false;
            for (size_t i = 3; i < args.size(); ++i) {
                if (args[i] == "--format" && i + 1 < args.size() && args[i + 1] == "json") { asJson = true; ++i; }
                else if (args[i] == "--json") asJson = true;
                else target = fs::u8path(args[i]);
            }
            std::vector<hexal::LoadedModule> allMods;
            std::error_code ec;
            auto parseOne = [&](const fs::path& f) {
                std::ifstream in(f, std::ios::binary);
                if (!in) return;
                std::ostringstream ss; ss << in.rdbuf();
                std::string src = ss.str();
                hexal::DiagnosticList d;
                hexal::Lexer lex(src, f.string());
                auto toks = lex.analyser(&d);
                hexal::Parser p(std::move(toks), f.string(), &d);
                hexal::LoadedModule lm;
                lm.nom = f.stem().string();
                lm.chemin = f.string();
                lm.source = std::move(src);
                lm.ast = p.analyser();
                allMods.push_back(std::move(lm));
            };
            if (fs::is_regular_file(target, ec)) {
                parseOne(target);
            } else if (fs::is_directory(target, ec)) {
                for (auto it = fs::recursive_directory_iterator(target, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
                    if (ec) break;
                    std::string ps = it->path().generic_string();
                    if (ps.find("/build/") != std::string::npos || ps.find("/dist/") != std::string::npos || ps.find("/.git/") != std::string::npos) continue;
                    if (it->is_regular_file(ec) && it->path().extension() == ".hex") parseOne(it->path());
                }
            } else {
                std::cerr << "Erreur HEXAL : cible introuvable : " << target.string() << "\n";
                return 1;
            }
            hexal::SecurityReport rep = hexal::analyserSecurite(allMods);
            std::cout << (asJson ? (rep.versJson() + "\n") : rep.formaterTexte());
            return rep.aRisquesCritiquesOuHauts() ? 1 : 0;
        }

        if (cmd == "dependances") {
            bool asJson = false;
            for (size_t i = 2; i < args.size(); ++i) {
                if ((args[i] == "--format" && i + 1 < args.size() && args[i + 1] == "json") || args[i] == "--json") asJson = true;
            }
            std::string rep;
            bool ok = hexal::PackageManager::verifierDependances(fs::current_path(), rep, asJson);
            std::cout << rep << (asJson ? "\n" : "");
            return ok ? 0 : 1;
        }
        if (cmd == "supprimer") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal supprimer <nom_paquet>\n"; return 1; }
            std::string msg;
            if (!hexal::PackageManager::supprimerPaquet(fs::current_path(), args[2], msg)) {
                std::cerr << "Erreur HEXAL : " << msg << "\n";
                return 1;
            }
            std::cout << msg << "\n";
            return 0;
        }
        if (cmd == "verifier-integrite") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal verifier-integrite <dossier_dist>\n"; return 1; }
            return verifierIntegriteDistribution(fs::u8path(args[2]));
        }

        if (cmd == "nouveau" || cmd == "creer") {
            if (args.size() < 3) {
                std::cerr << "Erreur HEXAL : indiquez le nom du nouveau projet.\n";
                return 1;
            }
            std::string nom = args[2];
            std::string modele = "console";
            for (size_t i = 3; i < args.size(); ++i) {
                if ((args[i] == "--modele" || args[i] == "-m") && i + 1 < args.size()) modele = args[++i];
            }
            std::string msg;
            if (!hexal::PackageManager::creerProjet(fs::u8path(nom), nom, msg, modele)) {
                std::cerr << "Erreur HEXAL : " << msg << "\n";
                return 1;
            }
            std::cout << msg << "\n";
            return 0;
        }
        if (cmd == "installer") {
            std::string msg;
            bool ok = (args.size() >= 3)
                ? hexal::PackageManager::installerPaquet(fs::current_path(), args[2], msg)
                : hexal::PackageManager::installerToutesDependances(fs::current_path(), msg);
            if (!ok) { std::cerr << "Erreur HEXAL : " << msg << "\n"; return 1; }
            std::cout << msg << "\n";
            return 0;
        }
        if (cmd == "mettre-a-jour" || cmd == "maj") {
            std::cout << "HEXAL " << HEXAL_VERSION << " est à jour.\n";
            if (fs::exists(fs::current_path() / "hexal.toml")) {
                std::string msg;
                if (hexal::PackageManager::installerToutesDependances(fs::current_path(), msg)) {
                    std::cout << "Dépendances du projet : " << msg << "\n";
                } else {
                    std::cerr << "Avertissement dépendances : " << msg << "\n";
                }
            }
            return 0;
        }
        if (cmd == "nettoyer") {
            std::error_code ec;
            uint64_t removed = 0;
            for (const char* dir : {"dist", "build_hexal", ".hexal_cache"}) {
                fs::path p = fs::current_path() / dir;
                if (fs::exists(p, ec)) removed += fs::remove_all(p, ec);
            }
            std::cout << "Nettoyage terminé (" << removed << " élément(s) supprimé(s)).\n";
            return 0;
        }
        if (cmd == "publier") {
            std::string cible = "windows-x64";
            std::string format = "dossier";
            std::string certPfx;
            bool skipQt = false;
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--cible" && i + 1 < args.size()) cible = args[++i];
                else if (args[i] == "--format" && i + 1 < args.size()) format = args[++i];
                else if (args[i] == "--certificat" && i + 1 < args.size()) certPfx = args[++i];
                else if (args[i] == "--sans-qt") skipQt = true;
            }
            return publierProjet(cible, format, skipQt, certPfx);
        }
        if (cmd == "verifier") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal verifier <fichier.hex>\n"; return 1; }
            fs::path entree = fs::u8path(args[2]);
            if (entree.extension() != ".hex") {
                std::cerr << "Erreur HEXAL : les fichiers sources doivent utiliser l'extension '.hex'.\n";
                return 1;
            }
            std::vector<hexal::LoadedModule> mods;
            hexal::SemaResult semaRes;
            if (!chargerEtVerifier(entree, mods, semaRes, true)) return 1;
            std::cout << "Vérification réussie (syntaxe, modules et types valides) : " << entree.string() << "\n";
            return 0;
        }
        if (cmd == "lancer" || cmd == "run") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal lancer <fichier.hex> [-- args...]\n"; return 1; }
            if (contientJokers(args[2])) { afficherErreurJokers(args[2]); return 1; }
            fs::path entree = fs::u8path(args[2]);
            std::vector<std::string> extra;
            for (size_t i = 3; i < args.size(); ++i) {
                if (args[i] == "--") continue;
                extra.push_back(args[i]);
            }
            return lancerFichier(entree, extra);
        }
        if (cmd == "compiler") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal compiler <fichier.hex> [-o sortie.exe] [--debug|--release]\n"; return 1; }
            fs::path entree = fs::u8path(args[2]);
            fs::path sortie;
            bool debugMode = false;
            int optLevel = 2;
            std::string cible = "windows-x64";
            bool emitIr = false, emitAsm = false, useCache = true;

            for (size_t i = 3; i < args.size(); ++i) {
                const std::string& arg = args[i];
                if (arg == "-o" && i + 1 < args.size()) sortie = fs::u8path(args[++i]);
                else if (arg == "--debug" || arg == "-O0") { debugMode = true; optLevel = 0; }
                else if (arg == "--release" || arg == "-O2") { debugMode = false; optLevel = 2; }
                else if (arg == "--cible" && i + 1 < args.size()) cible = args[++i];
                else if (arg == "--emettre-ir") emitIr = true;
                else if (arg == "--emettre-asm") emitAsm = true;
                else if (arg == "--sans-cache") useCache = false;
                else {
                    std::cerr << "Erreur HEXAL : option inconnue '" << arg << "'.\n";
                    return 1;
                }
            }
            return compilerFichier(entree, sortie, debugMode, optLevel, cible, emitIr, emitAsm, useCache);
        }
        if (cmd == "construire") {
            fs::path tomlPath = fs::current_path() / "hexal.toml";
            hexal::HexalManifest man;
            std::string err;
            if (!hexal::HexalManifest::charger(tomlPath, man, err)) {
                std::cerr << "Erreur HEXAL : " << err << "\n";
                return 1;
            }
            bool debugMode = (man.optimisation == "debug");
            int optLevel = debugMode ? 0 : 2;
            std::string cible = man.cible.empty() ? "windows-x64" : man.cible;
            bool useCache = true;
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--debug") { debugMode = true; optLevel = 0; }
                else if (args[i] == "--release") { debugMode = false; optLevel = 2; }
                else if (args[i] == "--cible" && i + 1 < args.size()) cible = args[++i];
                else if (args[i] == "--sans-cache") useCache = false;
            }
            fs::path entree = fs::current_path() / fs::u8path(man.pointEntree);
            std::string ext = (cible == "windows-x64") ? ".exe" : (cible == "linux-x64" ? ".elf" : ".macho");
            fs::path sortie = fs::current_path() / "dist" / (man.nom + ext);
            return compilerFichier(entree, sortie, debugMode, optLevel, cible, false, false, useCache);
        }
        if (cmd == "tester") {
            fs::path target = (args.size() >= 3) ? fs::u8path(args[2]) : (fs::current_path() / "tests");
            std::vector<fs::path> files;
            if (fs::is_regular_file(target)) {
                files.push_back(target);
            } else if (fs::is_directory(target)) {
                for (const auto& entry : fs::recursive_directory_iterator(target)) {
                    if (entry.is_regular_file() && entry.path().extension() == ".hex") {
                        files.push_back(entry.path());
                    }
                }
            } else {
                std::cerr << "Erreur HEXAL : cible de test introuvable : " << target.string() << "\n";
                return 1;
            }
            int passed = 0, failed = 0;
            for (const auto& f : files) {
                std::cout << "[TEST] " << f.filename().string() << " ... ";
                std::vector<hexal::LoadedModule> mods;
                hexal::SemaResult semaRes;
                if (!chargerEtVerifier(f, mods, semaRes)) { ++failed; continue; }
                hexal::IRBuilder builder;
                hexal::IRModule ir = builder.construire(mods);
                hexal::optimiserIR(ir, 2);
                hexal::IRVirtualMachine vm(ir);
                if (vm.executer({f.string()}) == 0) {
                    std::cout << "OK\n";
                    ++passed;
                } else {
                    std::cout << "ÉCHEC\n";
                    ++failed;
                }
            }
            std::cout << "\nBilan des tests : " << passed << " réussi(s), " << failed << " échec(s).\n";
            return failed == 0 ? 0 : 1;
        }
        if (cmd == "formater") {
            if (args.size() < 3) { std::cerr << "Utilisation : hexal formater <fichier.hex> [--verifier]\n"; return 1; }
            fs::path p = fs::u8path(args[2]);
            bool checkOnly = (args.size() >= 4 && args[3] == "--verifier");
            std::ifstream in(p, std::ios::binary);
            if (!in) { std::cerr << "Erreur HEXAL : impossible d'ouvrir '" << p.string() << "'.\n"; return 1; }
            std::ostringstream ss; ss << in.rdbuf();
            std::string orig = ss.str();
            in.close();
            std::string formatted = hexal::formaterSourceHexal(orig);
            if (checkOnly) {
                if (orig != formatted) {
                    std::cerr << "Formatage non conforme : " << p.string() << "\n";
                    return 1;
                }
                std::cout << "Formatage conforme : " << p.string() << "\n";
                return 0;
            }
            std::ofstream out(p, std::ios::binary | std::ios::trunc);
            out << formatted;
            std::cout << "Fichier formaté : " << p.string() << "\n";
            return 0;
        }

        std::cerr << "Erreur HEXAL : commande inconnue '" << cmd << "'. Utilisez 'hexal aide'.\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "Erreur HEXAL : " << e.what() << "\n";
        return 1;
    }
}
