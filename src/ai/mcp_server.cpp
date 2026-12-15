#include "ai/mcp_server.hpp"
#include "ai/ai_export.hpp"
#include "ai/security_analyzer.hpp"
#include "common/diagnostic.hpp"
#include "common/hx_version.hpp"
#include "ir/ir_builder.hpp"
#include "ir/ir_opt.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "sema/modules.hpp"
#include "sema/sema.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace hexal {

namespace {

// Minimal safe JSON value extractor for JSON-RPC 2.0 MCP requests
struct JVal {
    enum Type { Null, Bool, Num, Str, Obj, Arr } type = Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::unordered_map<std::string, JVal> obj;
    std::vector<JVal> arr;
};

struct MiniJson {
    const std::string& s;
    size_t p = 0;

    void ws() { while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p; }
    std::string parseStr() {
        std::string out;
        if (p >= s.size() || s[p] != '"') return out;
        ++p;
        while (p < s.size() && s[p] != '"') {
            if (s[p] == '\\' && p + 1 < s.size()) {
                ++p;
                switch (s[p]) {
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    default: out.push_back(s[p]); break;
                }
                ++p;
            } else {
                out.push_back(s[p++]);
            }
        }
        if (p < s.size() && s[p] == '"') ++p;
        return out;
    }
    JVal parse() {
        ws();
        JVal v;
        if (p >= s.size()) return v;
        char c = s[p];
        if (c == '"') { v.type = JVal::Str; v.str = parseStr(); return v; }
        if (c == '{') {
            v.type = JVal::Obj; ++p; ws();
            while (p < s.size() && s[p] != '}') {
                ws();
                std::string k = parseStr();
                ws(); if (p < s.size() && s[p] == ':') ++p;
                v.obj[k] = parse();
                ws(); if (p < s.size() && s[p] == ',') ++p;
                ws();
            }
            if (p < s.size() && s[p] == '}') ++p;
            return v;
        }
        if (c == '[') {
            v.type = JVal::Arr; ++p; ws();
            while (p < s.size() && s[p] != ']') {
                v.arr.push_back(parse());
                ws(); if (p < s.size() && s[p] == ',') ++p;
                ws();
            }
            if (p < s.size() && s[p] == ']') ++p;
            return v;
        }
        if (s.compare(p, 4, "true") == 0) { v.type = JVal::Bool; v.b = true; p += 4; return v; }
        if (s.compare(p, 5, "false") == 0) { v.type = JVal::Bool; v.b = false; p += 5; return v; }
        if (s.compare(p, 4, "null") == 0) { v.type = JVal::Null; p += 4; return v; }
        size_t st = p;
        if (s[p] == '-') ++p;
        while (p < s.size() && (std::isdigit(static_cast<unsigned char>(s[p])) || s[p] == '.' || s[p] == 'e' || s[p] == 'E' || s[p] == '+' || s[p] == '-')) ++p;
        if (p > st) {
            v.type = JVal::Num;
            try { v.num = std::stod(s.substr(st, p - st)); } catch (...) {}
            v.str = s.substr(st, p - st);
        } else {
            ++p;
        }
        return v;
    }
};

std::string getStrArg(const JVal& obj, const std::string& key, const std::string& def = "") {
    if (obj.type != JVal::Obj) return def;
    auto it = obj.obj.find(key);
    if (it == obj.obj.end() || it->second.type != JVal::Str) return def;
    return it->second.str;
}

std::string idToJson(const JVal& id) {
    if (id.type == JVal::Str) return "\"" + jsonEscape(id.str) + "\"";
    if (id.type == JVal::Num) return id.str.empty() ? std::to_string(static_cast<int64_t>(id.num)) : id.str;
    return "null";
}

// Strict sandbox confinement: prevents AI agents from escaping the allowed workspace root
bool resolveSandboxedPath(const fs::path& root, const std::string& rawPath, fs::path& outAbs, std::string& outErr) {
    if (rawPath.empty()) {
        outAbs = root;
        return true;
    }
    std::error_code ec;
    fs::path canonRoot = fs::weakly_canonical(root, ec);
    if (ec) canonRoot = fs::absolute(root, ec);
    fs::path p = fs::u8path(rawPath);
    if (!p.is_absolute()) p = canonRoot / p;
    fs::path canonTarget = fs::weakly_canonical(p, ec);
    if (ec) canonTarget = fs::absolute(p, ec);

    std::string rStr = canonRoot.generic_string();
    std::string tStr = canonTarget.generic_string();
#ifdef _WIN32
    std::transform(rStr.begin(), rStr.end(), rStr.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    std::transform(tStr.begin(), tStr.end(), tStr.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
#endif
    if (!rStr.empty() && rStr.back() != '/') rStr.push_back('/');
    if (tStr != canonRoot.generic_string() &&
        tStr.rfind(rStr, 0) != 0 &&
        (tStr + "/") != rStr) {
        outErr = "Accès refusé par la politique de sécurité MCP : chemin hors du répertoire autorisé (" + canonRoot.string() + ").";
        return false;
    }
    outAbs = canonTarget;
    return true;
}

int runChildCapture(const std::string& cmd, int timeoutMs, std::string& output) {
    output.clear();
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE rPipe = nullptr, wPipe = nullptr;
    if (!CreatePipe(&rPipe, &wPipe, &sa, 0)) return -1;
    SetHandleInformation(rPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wPipe;
    si.hStdError = wPipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    std::string mcmd = cmd;
    BOOL ok = CreateProcessA(nullptr, mcmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wPipe);
    if (!ok) { CloseHandle(rPipe); return -1; }

    DWORD waitRes = WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeoutMs > 0 ? timeoutMs : 15000));
    if (waitRes == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 124);
        output = "[TIMEOUT MCP] Exécution interrompue après dépassement du délai autorisé.";
        CloseHandle(rPipe); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        return 124;
    }
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(rPipe, buf, sizeof(buf), &got, nullptr) && got > 0) {
        output.append(buf, got);
    }
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(rPipe); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return static_cast<int>(code);
#else
    FILE* f = popen((cmd + " 2>&1").c_str(), "r");
    if (!f) return -1;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), f)) output += buf;
    int st = pclose(f);
    (void)timeoutMs;
    return WEXITSTATUS(st);
#endif
}

std::string buildToolsListJson() {
    return std::string("[") +
        R"MCP({"name":"hexal_project_inspect","description":"Inspecte la structure d'un projet HEXAL (hexal.toml, fichiers .hex, dépendances, ressources).","inputSchema":{"type":"object","properties":{"dossier":{"type":"string","description":"Chemin relatif du projet (défaut: racine)"}}}},)MCP" +
        R"MCP({"name":"hexal_compile","description":"Compile un fichier .hex en exécutable natif x86-64 autonome (sans C++).","inputSchema":{"type":"object","properties":{"fichier":{"type":"string"},"sortie":{"type":"string"},"cible":{"type":"string","enum":["windows-x64","linux-x64","macos-x64"]},"mode":{"type":"string","enum":["release","debug"]}},"required":["fichier"]}},)MCP" +
        R"MCP({"name":"hexal_run","description":"Exécute un fichier .hex dans la VM HEXAL IR (soumis aux permissions MCP et timeout).","inputSchema":{"type":"object","properties":{"fichier":{"type":"string"},"arguments":{"type":"array","items":{"type":"string"}}},"required":["fichier"]}},)MCP" +
        R"MCP({"name":"hexal_test","description":"Exécute les tests HEXAL d'un fichier ou d'un dossier.","inputSchema":{"type":"object","properties":{"cible":{"type":"string","description":"Fichier ou dossier de tests (défaut: tests)"}}}},)MCP" +
        R"MCP({"name":"hexal_analyze","description":"Analyse complète (AST, types, diagnostics, sécurité) au format JSON structuré.","inputSchema":{"type":"object","properties":{"fichier":{"type":"string"},"langue":{"type":"string","enum":["fr","en","es","de"]}},"required":["fichier"]}},)MCP" +
        R"MCP({"name":"hexal_get_diagnostics","description":"Retourne les diagnostics détaillés (codes, explications, suggestions et correctifs automatiques) d'un fichier ou d'un code source.","inputSchema":{"type":"object","properties":{"fichier":{"type":"string"},"code":{"type":"string"},"langue":{"type":"string","enum":["fr","en","es","de"]}}}},)MCP" +
        R"MCP({"name":"hexal_get_documentation","description":"Retourne la documentation machine-readable JSON d'un module standard ou de tout le langage HEXAL 3.1.","inputSchema":{"type":"object","properties":{"module":{"type":"string","description":"Nom du module standard (optionnel)"}}}},)MCP" +
        R"MCP({"name":"hexal_list_modules","description":"Liste les 31 modules standard HEXAL 3.1 et leur nombre de fonctions exportées.","inputSchema":{"type":"object","properties":{}}},)MCP" +
        R"MCP({"name":"hexal_inspect_function","description":"Inspecte la signature, l'arité et la documentation d'une fonction dans un module standard ou un fichier .hex.","inputSchema":{"type":"object","properties":{"nom":{"type":"string"},"module":{"type":"string"},"fichier":{"type":"string"}},"required":["nom"]}},)MCP" +
        R"MCP({"name":"hexal_create_project","description":"Crée un nouveau projet HEXAL 3.1 à partir d'un des 7 modèles officiels.","inputSchema":{"type":"object","properties":{"nom":{"type":"string"},"modele":{"type":"string","enum":["console","widgets","quick","bibliotheque","api","serveur","multiplateforme"]}},"required":["nom"]}})MCP" +
        "]";
}

std::string wrapToolTextResult(const std::string& text, bool isError = false) {
    return std::string("{\"content\":[{\"type\":\"text\",\"text\":\"") + jsonEscape(text) +
           "\"}],\"isError\":" + (isError ? "true" : "false") + "}";
}

std::string handleToolCall(const std::string& name, const JVal& args,
                           const McpPermissions& perms, const fs::path& hexalExePath) {
    if (name == "hexal_list_modules") {
        const auto& mods = ModuleResolver::modulesStandards();
        const auto& sigs = getStdlibSignatures();
        std::ostringstream o;
        o << "{\"schema_version\":\"" HEXAL_VERSION_STR "\",\"total\":" << mods.size() << ",\"modules\":[";
        for (size_t i = 0; i < mods.size(); ++i) {
            if (i) o << ",";
            size_t cnt = sigs.count(mods[i]) ? sigs.at(mods[i]).size() : 0;
            o << "{\"nom\":\"" << jsonEscape(mods[i]) << "\",\"nb_symboles\":" << cnt << "}";
        }
        o << "]}";
        return wrapToolTextResult(o.str());
    }

    if (name == "hexal_get_documentation") {
        std::string mod = getStrArg(args, "module", "");
        return wrapToolTextResult(exporterDocumentationJson(mod));
    }

    if (name == "hexal_inspect_function") {
        std::string fnName = getStrArg(args, "nom", "");
        std::string modName = getStrArg(args, "module", "");
        std::string fileArg = getStrArg(args, "fichier", "");
        if (!modName.empty()) {
            const auto& sigs = getStdlibSignatures();
            auto it = sigs.find(modName);
            if (it == sigs.end()) return wrapToolTextResult("Module standard inconnu : " + modName, true);
            for (const auto& s : it->second) {
                if (s.nom == fnName) {
                    std::ostringstream o;
                    o << "{\"module\":\"" << jsonEscape(modName) << "\",\"nom\":\"" << jsonEscape(s.nom)
                      << "\",\"type\":\"" << jsonEscape(s.type ? s.type->toString() : "auto")
                      << "\",\"min_args\":" << s.minArgs << ",\"max_args\":" << s.maxArgs
                      << ",\"doc\":\"" << jsonEscape(s.doc) << "\"}";
                    return wrapToolTextResult(o.str());
                }
            }
            return wrapToolTextResult("Fonction '" + fnName + "' introuvable dans le module '" + modName + "'.", true);
        }
        if (!fileArg.empty()) {
            fs::path fp; std::string perr;
            if (!resolveSandboxedPath(perms.racine, fileArg, fp, perr)) return wrapToolTextResult(perr, true);
            std::vector<LoadedModule> mods;
            DiagnosticList ld;
            ModuleResolver res;
            if (!res.chargerGraphe(fp, mods, ld)) return wrapToolTextResult("Impossible de charger : " + fp.string(), true);
            SemanticAnalyzer sema;
            auto sr = sema.analyserModules(mods);
            for (const auto& s : sr.symboles) {
                if (s.nom == fnName) {
                    std::ostringstream o;
                    o << "{\"nom\":\"" << jsonEscape(s.nom) << "\",\"type\":\"" << jsonEscape(s.type ? s.type->toString() : "auto")
                      << "\",\"asynchrone\":" << (s.estAsynchrone ? "true" : "false")
                      << ",\"min_args\":" << s.minArgs << ",\"max_args\":" << s.maxArgs
                      << ",\"fichier\":\"" << jsonEscape(s.defLoc.fichier) << "\",\"ligne\":" << s.defLoc.ligne
                      << ",\"doc\":\"" << jsonEscape(s.doc) << "\"}";
                    return wrapToolTextResult(o.str());
                }
            }
            return wrapToolTextResult("Symbole '" + fnName + "' introuvable dans " + fp.string(), true);
        }
        // Search across all stdlib modules
        for (const auto& kv : getStdlibSignatures()) {
            for (const auto& s : kv.second) {
                if (s.nom == fnName) {
                    std::ostringstream o;
                    o << "{\"module\":\"" << jsonEscape(kv.first) << "\",\"nom\":\"" << jsonEscape(s.nom)
                      << "\",\"type\":\"" << jsonEscape(s.type ? s.type->toString() : "auto")
                      << "\",\"min_args\":" << s.minArgs << ",\"max_args\":" << s.maxArgs
                      << ",\"doc\":\"" << jsonEscape(s.doc) << "\"}";
                    return wrapToolTextResult(o.str());
                }
            }
        }
        return wrapToolTextResult("Fonction '" + fnName + "' introuvable.", true);
    }

    if (name == "hexal_project_inspect") {
        fs::path dir; std::string perr;
        if (!resolveSandboxedPath(perms.racine, getStrArg(args, "dossier", ""), dir, perr)) {
            return wrapToolTextResult(perr, true);
        }
        std::ostringstream o;
        o << "{\"schema_version\":\"" HEXAL_VERSION_STR "\",\"dossier\":\"" << jsonEscape(dir.string()) << "\"";
        HexalManifest man; std::string merr;
        if (fs::exists(dir / "hexal.toml") && HexalManifest::charger(dir / "hexal.toml", man, merr)) {
            o << ",\"manifeste\":{\"nom\":\"" << jsonEscape(man.nom) << "\",\"version\":\"" << jsonEscape(man.version)
              << "\",\"point_entree\":\"" << jsonEscape(man.pointEntree) << "\",\"type\":\"" << jsonEscape(man.typeProjet)
              << "\",\"dependances\":[";
            for (size_t i = 0; i < man.dependances.size(); ++i) {
                if (i) o << ",";
                o << "{\"nom\":\"" << jsonEscape(man.dependances[i].nom) << "\",\"version\":\"" << jsonEscape(man.dependances[i].version) << "\"}";
            }
            o << "]}";
        } else {
            o << ",\"manifeste\":null";
        }
        o << ",\"fichiers_hex\":[";
        std::error_code ec;
        size_t cnt = 0;
        for (auto it = fs::recursive_directory_iterator(dir, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            auto p = it->path();
            std::string ps = p.generic_string();
            if (ps.find("/build/") != std::string::npos || ps.find("/.git/") != std::string::npos || ps.find("/dist/") != std::string::npos) continue;
            if (it->is_regular_file(ec) && p.extension() == ".hex") {
                if (cnt++) o << ",";
                o << "\"" << jsonEscape(fs::relative(p, dir, ec).generic_string()) << "\"";
                if (cnt >= 200) break;
            }
        }
        o << "]}";
        return wrapToolTextResult(o.str());
    }

    if (name == "hexal_get_diagnostics" || name == "hexal_analyze") {
        DiagLang lang = parseDiagLang(getStrArg(args, "langue", "fr"));
        std::string inlineCode = getStrArg(args, "code", "");
        std::string fileArg = getStrArg(args, "fichier", "");

        if (!inlineCode.empty() && name == "hexal_get_diagnostics") {
            DiagnosticList diags;
            Lexer lex(inlineCode, "<mcp>");
            auto toks = lex.analyser(&diags);
            std::unordered_map<std::string, std::string> sources = {{"<mcp>", inlineCode}};
            if (!diags.contientErreurs()) {
                Parser parser(std::move(toks), "<mcp>", &diags);
                Programme prog = parser.analyser();
                if (!diags.contientErreurs()) {
                    SemanticAnalyzer sema;
                    auto sr = sema.analyserProgramme(prog);
                    for (const auto& d : sr.diags.tous()) diags.ajouter(d);
                }
            }
            return wrapToolTextResult(exporterDiagnosticsJson(diags, sources, lang));
        }

        fs::path fp; std::string perr;
        if (!resolveSandboxedPath(perms.racine, fileArg, fp, perr)) return wrapToolTextResult(perr, true);
        std::vector<LoadedModule> mods;
        DiagnosticList ld;
        ModuleResolver res;
        bool loaded = res.chargerGraphe(fp, mods, ld);
        std::unordered_map<std::string, std::string> sources;
        for (const auto& m : mods) sources[m.chemin] = m.source;
        if (sources.empty() && fs::exists(fp)) {
            std::ifstream f(fp, std::ios::binary); std::ostringstream ss; ss << f.rdbuf();
            sources[fp.string()] = ss.str();
        }
        if (!loaded || ld.contientErreurs()) {
            return wrapToolTextResult(exporterDiagnosticsJson(ld, sources, lang));
        }
        SemanticAnalyzer sema;
        SemaResult sr = sema.analyserModules(mods);
        if (name == "hexal_get_diagnostics") {
            return wrapToolTextResult(exporterDiagnosticsJson(sr.diags, sources, lang));
        }
        SecurityReport sec = analyserSecurite(mods);
        return wrapToolTextResult(exporterAnalyseCompleteJson(mods, sr, sec, sources, lang));
    }

    if (name == "hexal_create_project") {
        if (perms.lectureSeule) {
            return wrapToolTextResult("Permission refusée : serveur MCP lancé en mode lecture seule (--lecture-seule).", true);
        }
        std::string projName = getStrArg(args, "nom", "");
        std::string modele = getStrArg(args, "modele", "console");
        fs::path target; std::string perr;
        if (!resolveSandboxedPath(perms.racine, projName, target, perr)) return wrapToolTextResult(perr, true);
        std::string msg;
        if (!PackageManager::creerProjet(target, target.filename().string(), msg, modele)) {
            return wrapToolTextResult(msg, true);
        }
        return wrapToolTextResult("{\"ok\":true,\"dossier\":\"" + jsonEscape(target.string()) + "\",\"modele\":\"" + jsonEscape(modele) + "\"}");
    }

    if (name == "hexal_compile") {
        if (perms.lectureSeule) {
            return wrapToolTextResult("Permission refusée : compilation sur disque désactivée en mode --lecture-seule.", true);
        }
        fs::path fp; std::string perr;
        if (!resolveSandboxedPath(perms.racine, getStrArg(args, "fichier", ""), fp, perr)) return wrapToolTextResult(perr, true);
        std::string cible = getStrArg(args, "cible", "windows-x64");
        std::string mode = getStrArg(args, "mode", "release");
        std::string sortie = getStrArg(args, "sortie", "");
        std::ostringstream cmd;
        cmd << "\"" << hexalExePath.string() << "\" compiler \"" << fp.string() << "\" --cible " << cible
            << (mode == "debug" ? " --debug" : " --release");
        if (!sortie.empty()) {
            fs::path sp;
            if (!resolveSandboxedPath(perms.racine, sortie, sp, perr)) return wrapToolTextResult(perr, true);
            cmd << " -o \"" << sp.string() << "\"";
        }
        std::string out;
        int code = runChildCapture(cmd.str(), perms.timeoutMs, out);
        return wrapToolTextResult("{\"code\":" + std::to_string(code) + ",\"sortie\":\"" + jsonEscape(out) + "\"}", code != 0);
    }

    if (name == "hexal_run" || name == "hexal_test") {
        if (!perms.autoriserExecution) {
            return wrapToolTextResult("Permission refusée : exécution désactivée par la politique MCP (--sans-execution).", true);
        }
        std::string targetArg = getStrArg(args, name == "hexal_run" ? "fichier" : "cible", name == "hexal_test" ? "tests" : "");
        fs::path fp; std::string perr;
        if (!resolveSandboxedPath(perms.racine, targetArg, fp, perr)) return wrapToolTextResult(perr, true);
        std::ostringstream cmd;
        cmd << "\"" << hexalExePath.string() << "\" " << (name == "hexal_run" ? "lancer" : "tester") << " \"" << fp.string() << "\"";
        std::string out;
        int code = runChildCapture(cmd.str(), perms.timeoutMs, out);
        return wrapToolTextResult("{\"code\":" + std::to_string(code) + ",\"sortie\":\"" + jsonEscape(out) + "\"}", code != 0);
    }

    return wrapToolTextResult("Outil MCP inconnu : " + name, true);
}

} // namespace

int runMcpServer(const McpPermissions& perms, const fs::path& hexalExePath) {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        MiniJson mj{line, 0};
        JVal req = mj.parse();
        if (req.type != JVal::Obj) continue;

        std::string method = getStrArg(req, "method", "");
        bool hasId = req.obj.count("id") > 0;
        JVal id = hasId ? req.obj["id"] : JVal{};
        JVal params = req.obj.count("params") ? req.obj["params"] : JVal{};

        if (!hasId) {
            // JSON-RPC Notification (e.g. notifications/initialized) -> no response
            continue;
        }

        auto sendResult = [&](const std::string& resJson) {
            std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << idToJson(id) << ",\"result\":" << resJson << "}\n" << std::flush;
        };
        auto sendError = [&](int code, const std::string& msg) {
            std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << idToJson(id)
                      << ",\"error\":{\"code\":" << code << ",\"message\":\"" << jsonEscape(msg) << "\"}}\n" << std::flush;
        };

        if (method == "initialize") {
            sendResult("{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{},\"resources\":{}},\"serverInfo\":{\"name\":\"hexal-mcp\",\"version\":\"" HEXAL_VERSION_STR "\"}}");
        } else if (method == "ping") {
            sendResult("{}");
        } else if (method == "tools/list") {
            sendResult("{\"tools\":" + buildToolsListJson() + "}");
        } else if (method == "tools/call") {
            std::string toolName = getStrArg(params, "name", "");
            JVal toolArgs = (params.type == JVal::Obj && params.obj.count("arguments")) ? params.obj["arguments"] : JVal{};
            sendResult(handleToolCall(toolName, toolArgs, perms, hexalExePath));
        } else if (method == "resources/list") {
            sendResult("{\"resources\":["
                "{\"uri\":\"hexal://modules\",\"name\":\"Modules standard HEXAL " HEXAL_VERSION_STR "\",\"mimeType\":\"application/json\"},"
                "{\"uri\":\"hexal://errors\",\"name\":\"Catalogue des codes d'erreur HEXAL\",\"mimeType\":\"application/json\"},"
                "{\"uri\":\"hexal://context\",\"name\":\"Contexte IA officiel HEXAL " HEXAL_VERSION_STR "\",\"mimeType\":\"text/markdown\"}"
                "]}");
        } else if (method == "resources/read") {
            std::string uri = getStrArg(params, "uri", "");
            if (uri == "hexal://modules" || uri == "hexal://errors") {
                sendResult("{\"contents\":[{\"uri\":\"" + jsonEscape(uri) + "\",\"mimeType\":\"application/json\",\"text\":\"" +
                           jsonEscape(exporterDocumentationJson()) + "\"}]}");
            } else if (uri == "hexal://context") {
                std::string ctx = "# HEXAL " HEXAL_VERSION_STR " — Contexte IA officiel\nLangage compilé natif x86-64 en français avec " + std::to_string(ModuleResolver::modulesStandards().size()) + " modules standard.\n";
                fs::path rootCtx = hexalExePath.parent_path() / "HEXAL_AI_CONTEXT.md";
                fs::path subCtx = hexalExePath.parent_path() / "docs" / "ai" / "HEXAL_AI_CONTEXT.md";
                fs::path ctxFile = fs::exists(rootCtx) ? rootCtx : subCtx;
                if (fs::exists(ctxFile)) {
                    std::ifstream f(ctxFile, std::ios::binary);
                    std::ostringstream ss; ss << f.rdbuf();
                    ctx = ss.str();
                }
                sendResult("{\"contents\":[{\"uri\":\"hexal://context\",\"mimeType\":\"text/markdown\",\"text\":\"" +
                           jsonEscape(ctx) + "\"}]}");
            } else {
                sendError(-32602, "Ressource MCP inconnue : " + uri);
            }
        } else {
            sendError(-32601, "Méthode MCP inconnue : " + method);
        }
    }
    return 0;
}

} // namespace hexal
