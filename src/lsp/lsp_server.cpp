#include "lsp/lsp_server.hpp"
#include "common/hx_version.hpp"
#include "lexer/lexer.hpp"
#include "parser/formatter.hpp"
#include "parser/parser.hpp"
#include "sema/modules.hpp"
#include "sema/sema.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace hexal {

namespace {

// --- Minimal JSON value for LSP JSON-RPC ---
struct JVal {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<JVal> arr;
    std::map<std::string, JVal> obj;

    static JVal makeNull() { return {}; }
    static JVal makeBool(bool v) { JVal j; j.kind = Bool; j.b = v; return j; }
    static JVal makeNum(double v) { JVal j; j.kind = Num; j.num = v; return j; }
    static JVal makeStr(std::string s) { JVal j; j.kind = Str; j.str = std::move(s); return j; }
    static JVal makeArr() { JVal j; j.kind = Arr; return j; }
    static JVal makeObj() { JVal j; j.kind = Obj; return j; }

    const JVal* get(const std::string& k) const {
        if (kind != Obj) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string asStr(const std::string& def = "") const { return kind == Str ? str : def; }
    int asInt(int def = 0) const { return kind == Num ? static_cast<int>(num) : def; }
};

std::string jEscape(const std::string& s) {
    std::string r = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); r += buf; }
                else r += static_cast<char>(c);
        }
    }
    return r + "\"";
}

std::string jDump(const JVal& v) {
    switch (v.kind) {
        case JVal::Null: return "null";
        case JVal::Bool: return v.b ? "true" : "false";
        case JVal::Num: {
            if (static_cast<double>(static_cast<int64_t>(v.num)) == v.num)
                return std::to_string(static_cast<int64_t>(v.num));
            std::ostringstream o; o << v.num; return o.str();
        }
        case JVal::Str: return jEscape(v.str);
        case JVal::Arr: {
            std::string r = "[";
            for (size_t i = 0; i < v.arr.size(); ++i) { if (i) r += ","; r += jDump(v.arr[i]); }
            return r + "]";
        }
        case JVal::Obj: {
            std::string r = "{";
            bool first = true;
            for (const auto& kv : v.obj) {
                if (!first) r += ",";
                first = false;
                r += jEscape(kv.first) + ":" + jDump(kv.second);
            }
            return r + "}";
        }
    }
    return "null";
}

class JParser {
    const std::string& s_;
    size_t p_ = 0;
    void ws() { while (p_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[p_]))) ++p_; }
    std::string parseString() {
        if (p_ >= s_.size() || s_[p_] != '"') return "";
        ++p_;
        std::string r;
        while (p_ < s_.size()) {
            char c = s_[p_++];
            if (c == '"') break;
            if (c == '\\' && p_ < s_.size()) {
                char e = s_[p_++];
                if (e == 'n') r += '\n';
                else if (e == 'r') r += '\r';
                else if (e == 't') r += '\t';
                else if (e == 'u' && p_ + 4 <= s_.size()) {
                    unsigned long cp = std::stoul(s_.substr(p_, 4), nullptr, 16);
                    p_ += 4;
                    if (cp < 0x80) r += static_cast<char>(cp);
                } else r += e;
            } else r += c;
        }
        return r;
    }
public:
    explicit JParser(const std::string& s) : s_(s) {}
    JVal parse() {
        ws();
        if (p_ >= s_.size()) return JVal::makeNull();
        char c = s_[p_];
        if (c == '"') return JVal::makeStr(parseString());
        if (c == '{') {
            ++p_;
            JVal o = JVal::makeObj();
            ws();
            if (p_ < s_.size() && s_[p_] == '}') { ++p_; return o; }
            while (p_ < s_.size()) {
                ws();
                std::string k = parseString();
                ws(); if (p_ < s_.size() && s_[p_] == ':') ++p_;
                o.obj[k] = parse();
                ws();
                if (p_ < s_.size() && s_[p_] == ',') { ++p_; continue; }
                if (p_ < s_.size() && s_[p_] == '}') { ++p_; break; }
                break;
            }
            return o;
        }
        if (c == '[') {
            ++p_;
            JVal a = JVal::makeArr();
            ws();
            if (p_ < s_.size() && s_[p_] == ']') { ++p_; return a; }
            while (p_ < s_.size()) {
                a.arr.push_back(parse());
                ws();
                if (p_ < s_.size() && s_[p_] == ',') { ++p_; continue; }
                if (p_ < s_.size() && s_[p_] == ']') { ++p_; break; }
                break;
            }
            return a;
        }
        if (s_.compare(p_, 4, "true") == 0) { p_ += 4; return JVal::makeBool(true); }
        if (s_.compare(p_, 5, "false") == 0) { p_ += 5; return JVal::makeBool(false); }
        if (s_.compare(p_, 4, "null") == 0) { p_ += 4; return JVal::makeNull(); }
        size_t st = p_;
        if (s_[p_] == '-') ++p_;
        while (p_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[p_])) || s_[p_] == '.' || s_[p_] == 'e' || s_[p_] == 'E' || s_[p_] == '+' || s_[p_] == '-')) ++p_;
        try { return JVal::makeNum(std::stod(s_.substr(st, p_ - st))); } catch (...) { return JVal::makeNull(); }
    }
};

std::string uriToPath(const std::string& uri) {
    std::string p = uri;
    if (p.rfind("file:///", 0) == 0) p = p.substr(8);
    else if (p.rfind("file://", 0) == 0) p = p.substr(7);
    std::string decoded;
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i] == '%' && i + 2 < p.size()) {
            try {
                decoded.push_back(static_cast<char>(std::stoul(p.substr(i + 1, 2), nullptr, 16)));
                i += 2;
                continue;
            } catch (...) {}
        }
        decoded.push_back(p[i]);
    }
#ifdef _WIN32
    std::replace(decoded.begin(), decoded.end(), '/', '\\');
#endif
    return decoded;
}

std::string pathToUri(const std::string& path) {
    std::string p = path;
    std::replace(p.begin(), p.end(), '\\', '/');
    if (p.size() >= 2 && p[1] == ':') return "file:///" + p;
    if (!p.empty() && p[0] == '/') return "file://" + p;
    return "file:///" + p;
}

struct DocState {
    std::string uri;
    std::string path;
    std::string text;
    SemaResult sema;
};

void sendLspMessage(const JVal& msg) {
    std::string body = jDump(msg);
    std::string header = "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    std::fwrite(header.data(), 1, header.size(), stdout);
    std::fwrite(body.data(), 1, body.size(), stdout);
    std::fflush(stdout);
}

bool readLspMessage(std::string& outBody) {
    size_t contentLen = 0;
    std::string line;
    while (true) {
        line.clear();
        int ch;
        while ((ch = std::fgetc(stdin)) != EOF) {
            if (ch == '\n') break;
            if (ch != '\r') line.push_back(static_cast<char>(ch));
        }
        if (ch == EOF && line.empty()) return false;
        if (line.empty()) break;
        if (line.rfind("Content-Length:", 0) == 0 || line.rfind("content-length:", 0) == 0) {
            contentLen = static_cast<size_t>(std::stoull(line.substr(15)));
        }
    }
    if (contentLen == 0) return false;
    outBody.resize(contentLen);
    size_t got = std::fread(outBody.data(), 1, contentLen, stdin);
    return got == contentLen;
}

JVal makeRange(int line1, int col1, int endLine1, int endCol1) {
    JVal r = JVal::makeObj();
    JVal s = JVal::makeObj(), e = JVal::makeObj();
    s.obj["line"] = JVal::makeNum(std::max(0, line1 - 1));
    s.obj["character"] = JVal::makeNum(std::max(0, col1 - 1));
    e.obj["line"] = JVal::makeNum(std::max(0, endLine1 - 1));
    e.obj["character"] = JVal::makeNum(std::max(0, endCol1 - 1));
    r.obj["start"] = std::move(s);
    r.obj["end"] = std::move(e);
    return r;
}

std::string wordAtPos(const std::string& text, int line0, int col0, std::string& beforeDot) {
    beforeDot.clear();
    std::istringstream iss(text);
    std::string l;
    int cur = 0;
    while (std::getline(iss, l)) {
        if (cur == line0) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            int pos = std::clamp(col0, 0, static_cast<int>(l.size()));
            int b = pos, e = pos;
            auto isId = [](unsigned char c) { return std::isalnum(c) || c == '_' || c >= 128; };
            while (b > 0 && isId(static_cast<unsigned char>(l[b - 1]))) --b;
            while (e < static_cast<int>(l.size()) && isId(static_cast<unsigned char>(l[e]))) ++e;
            if (b > 0 && l[b - 1] == '.') {
                int pb = b - 1;
                int pe = pb;
                while (pb > 0 && isId(static_cast<unsigned char>(l[pb - 1]))) --pb;
                beforeDot = l.substr(pb, pe - pb);
            }
            return l.substr(b, e - b);
        }
        ++cur;
    }
    return "";
}

void analyzeAndPublish(DocState& doc) {
    DiagnosticList diags;
    std::vector<LoadedModule> mods;
    std::filesystem::path fpath = std::filesystem::u8path(doc.path);

    Lexer lex(doc.text, doc.path);
    auto toks = lex.analyser(&diags);
    Parser parser(std::move(toks), doc.path, &diags);
    Programme prog = parser.analyser();

    // Load any referenced local modules from disk for full cross-module diagnostics & go-to-def
    if (fpath.has_parent_path()) {
        ModuleResolver resolver;
        for (const auto& s : prog.instructions) {
            if (auto imp = std::dynamic_pointer_cast<ImporterStmt>(s)) {
                if (ModuleResolver::estModuleStandard(imp->module)) continue;
                std::filesystem::path mp;
                if (ModuleResolver::resoudreCheminModule(imp->module, fpath.parent_path(), mp)) {
                    DiagnosticList subDiags;
                    std::vector<LoadedModule> subMods;
                    if (resolver.chargerGraphe(mp, subMods, subDiags)) {
                        for (auto& sm : subMods) {
                            if (sm.nom == "__principal__") sm.nom = imp->module;
                            mods.push_back(std::move(sm));
                        }
                    }
                }
            }
        }
    }

    LoadedModule mainMod;
    mainMod.nom = "__principal__";
    mainMod.chemin = doc.path;
    mainMod.source = doc.text;
    mainMod.ast = std::move(prog);
    mods.push_back(std::move(mainMod));

    SemanticAnalyzer sema;
    doc.sema = sema.analyserModules(mods);

    // Combine lex/parse + sema diagnostics for current document
    JVal dArr = JVal::makeArr();
    auto addDiag = [&](const Diagnostic& d) {
        if (!d.loc.fichier.empty() && d.loc.fichier != doc.path) return;
        JVal jd = JVal::makeObj();
        int endCol = d.loc.finColonne > d.loc.colonne ? d.loc.finColonne : d.loc.colonne + 5;
        jd.obj["range"] = makeRange(d.loc.ligne, d.loc.colonne, d.loc.finLigne, endCol);
        jd.obj["severity"] = JVal::makeNum(d.severite == DiagSeverite::Erreur ? 1 : (d.severite == DiagSeverite::Avertissement ? 2 : 3));
        jd.obj["code"] = JVal::makeStr(d.code);
        jd.obj["source"] = JVal::makeStr("hexal");
        jd.obj["message"] = JVal::makeStr(d.message + (d.conseil.empty() ? "" : ("\nConseil : " + d.conseil)));
        dArr.arr.push_back(std::move(jd));
    };
    for (const auto& d : diags.tous()) addDiag(d);
    for (const auto& d : doc.sema.diags.tous()) addDiag(d);

    JVal notif = JVal::makeObj();
    notif.obj["jsonrpc"] = JVal::makeStr("2.0");
    notif.obj["method"] = JVal::makeStr("textDocument/publishDiagnostics");
    JVal params = JVal::makeObj();
    params.obj["uri"] = JVal::makeStr(doc.uri);
    params.obj["diagnostics"] = std::move(dArr);
    notif.obj["params"] = std::move(params);
    sendLspMessage(notif);
}

const std::vector<std::pair<std::string, std::string>>& keywordDocs() {
    static const std::vector<std::pair<std::string, std::string>> kw = {
        {"variable", "Déclare une variable mutable : `variable nom: type = valeur`"},
        {"constante", "Déclare une constante immuable : `constante PI = 3.14159`"},
        {"affecter", "Modifie une variable existante : `affecter x = 10`"},
        {"si", "Démarre une condition : `si cond alors ... sinon si ... sinon ... fin`"},
        {"alors", "Introduit le corps d'une branche conditionnelle."},
        {"sinon", "Introduit la branche alternative d'une condition."},
        {"sinonsi", "Condition alternative (synonyme de `sinon si`)."},
        {"fin", "Termine un bloc (condition, boucle, fonction, classe, essayer)."},
        {"repeter", "Répète un bloc N fois : `repeter 5 fois ... fin`"},
        {"fois", "Complète une boucle `repeter`."},
        {"tantque", "Boucle tant qu'une condition est vraie : `tantque cond faire ... fin`"},
        {"pour", "Boucle `pour x dans collection faire` ou `pour i de 1 a 10 faire`."},
        {"dans", "Itération ou test d'appartenance dans une collection."},
        {"faire", "Introduit le corps d'une boucle `tantque` ou `pour`."},
        {"selon", "Correspondance de motifs : `selon x; cas 1 alors ... defaut ... fin`."},
        {"cas", "Branche d'un bloc `selon`."},
        {"defaut", "Branche par défaut d'un bloc `selon`."},
        {"arreter", "Interrompt la boucle courante (break)."},
        {"continuer", "Passe à l'itération suivante (continue)."},
        {"fonction", "Déclare une fonction ou lambda : `fonction nom(a: entier) -> entier ... fin`"},
        {"asynchrone", "Déclare une fonction asynchrone exécutée sur un fil natif : `asynchrone fonction f() ... fin`"},
        {"attendre", "Attend le résultat d'une tâche asynchrone : `variable r = attendre tache`"},
        {"retourner", "Renvoie une valeur depuis une fonction."},
        {"classe", "Déclare une classe orientée objet (avec `herite`, `implemente`, `constructeur`)."},
        {"structure", "Déclare une structure de données typée."},
        {"interface", "Déclare une interface / protocole."},
        {"enumeration", "Déclare une énumération avec variantes simples ou typées."},
        {"constructeur", "Constructeur d'une classe."},
        {"moi", "Référence vers l'instance courante d'une classe/structure."},
        {"super", "Appelle le constructeur ou une méthode de la classe parente."},
        {"public", "Visibilité publique d'un attribut ou d'une méthode."},
        {"prive", "Visibilité privée restreinte à la classe courante."},
        {"essayer", "Démarre un bloc de gestion d'erreurs : `essayer ... attraper e ... enfin ... fin`"},
        {"attraper", "Intercepte une exception (optionnellement typée `attraper e: ErreurFichier`)."},
        {"enfin", "Bloc exécuté dans tous les cas après `essayer`/`attraper`."},
        {"lever", "Lève une exception : `lever ErreurValeur(\"invalide\")`."},
        {"importer", "Importe un module standard ou local : `importer math`."},
        {"depuis", "Importe des symboles précis : `depuis math importer racine, PI`."},
        {"comme", "Définit un alias d'importation."},
        {"type", "Définit un alias de type : `type Identifiant = entier`."},
        {"et", "ET logique avec court-circuit."},
        {"ou", "OU logique avec court-circuit."},
        {"non", "Négation logique."},
        {"vrai", "Littéral booléen vrai."},
        {"faux", "Littéral booléen faux."},
        {"nul", "Valeur nulle (absence de valeur)."}
    };
    return kw;
}

} // namespace

int runLspServer() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::unordered_map<std::string, DocState> docs;
    bool shutdownRequested = false;

    std::string raw;
    while (readLspMessage(raw)) {
        JParser jp(raw);
        JVal req = jp.parse();
        std::string method = req.get("method") ? req.get("method")->asStr() : "";
        const JVal* id = req.get("id");
        const JVal* params = req.get("params");

        auto reply = [&](JVal result) {
            if (!id) return;
            JVal resp = JVal::makeObj();
            resp.obj["jsonrpc"] = JVal::makeStr("2.0");
            resp.obj["id"] = *id;
            resp.obj["result"] = std::move(result);
            sendLspMessage(resp);
        };

        if (method == "initialize") {
            JVal caps = JVal::makeObj();
            caps.obj["textDocumentSync"] = JVal::makeNum(1); // Full document sync
            JVal comp = JVal::makeObj();
            JVal trigs = JVal::makeArr();
            trigs.arr.push_back(JVal::makeStr("."));
            trigs.arr.push_back(JVal::makeStr(":"));
            comp.obj["triggerCharacters"] = std::move(trigs);
            caps.obj["completionProvider"] = std::move(comp);
            caps.obj["hoverProvider"] = JVal::makeBool(true);
            caps.obj["definitionProvider"] = JVal::makeBool(true);
            caps.obj["referencesProvider"] = JVal::makeBool(true);
            caps.obj["renameProvider"] = JVal::makeBool(true);
            caps.obj["documentSymbolProvider"] = JVal::makeBool(true);
            caps.obj["documentFormattingProvider"] = JVal::makeBool(true);

            JVal res = JVal::makeObj();
            res.obj["capabilities"] = std::move(caps);
            JVal info = JVal::makeObj();
            info.obj["name"] = JVal::makeStr("hexal-lsp");
            info.obj["version"] = JVal::makeStr(HEXAL_VERSION_STR);
            res.obj["serverInfo"] = std::move(info);
            reply(std::move(res));
        } else if (method == "shutdown") {
            shutdownRequested = true;
            reply(JVal::makeNull());
        } else if (method == "exit") {
            return shutdownRequested ? 0 : 1;
        } else if (method == "textDocument/didOpen" && params) {
            if (const JVal* td = params->get("textDocument")) {
                std::string uri = td->get("uri") ? td->get("uri")->asStr() : "";
                DocState ds;
                ds.uri = uri;
                ds.path = uriToPath(uri);
                ds.text = td->get("text") ? td->get("text")->asStr() : "";
                analyzeAndPublish(ds);
                docs[uri] = std::move(ds);
            }
        } else if (method == "textDocument/didChange" && params) {
            if (const JVal* td = params->get("textDocument")) {
                std::string uri = td->get("uri") ? td->get("uri")->asStr() : "";
                auto it = docs.find(uri);
                const JVal* changes = params->get("contentChanges");
                if (it != docs.end() && changes && changes->kind == JVal::Arr && !changes->arr.empty()) {
                    const JVal* txt = changes->arr.back().get("text");
                    if (txt) {
                        it->second.text = txt->asStr();
                        analyzeAndPublish(it->second);
                    }
                }
            }
        } else if (method == "textDocument/didSave" && params) {
            if (const JVal* td = params->get("textDocument")) {
                std::string uri = td->get("uri") ? td->get("uri")->asStr() : "";
                auto it = docs.find(uri);
                if (it != docs.end()) analyzeAndPublish(it->second);
            }
        } else if (method == "textDocument/didClose" && params) {
            if (const JVal* td = params->get("textDocument")) {
                docs.erase(td->get("uri") ? td->get("uri")->asStr() : "");
            }
        } else if (method == "textDocument/completion" && params) {
            JVal items = JVal::makeArr();
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            int line0 = params->get("position") && params->get("position")->get("line") ? params->get("position")->get("line")->asInt() : 0;
            int col0 = params->get("position") && params->get("position")->get("character") ? params->get("position")->get("character")->asInt() : 0;

            auto addItem = [&](const std::string& label, int kind, const std::string& detail, const std::string& doc) {
                JVal it = JVal::makeObj();
                it.obj["label"] = JVal::makeStr(label);
                it.obj["kind"] = JVal::makeNum(kind);
                it.obj["detail"] = JVal::makeStr(detail);
                it.obj["documentation"] = JVal::makeStr(doc);
                items.arr.push_back(std::move(it));
            };

            auto dit = docs.find(uri);
            std::string beforeDot;
            if (dit != docs.end()) wordAtPos(dit->second.text, line0, col0, beforeDot);

            if (!beforeDot.empty() && dit != docs.end()) {
                // Member completion for module or class
                const auto& stdMods = getStdlibSignatures();
                std::string targetMod = beforeDot;
                for (const auto& s : dit->second.sema.symboles) {
                    if (s.nom == beforeDot && s.type && s.type->kind == TypeKind::Module) targetMod = s.type->nom;
                    if (s.nom == beforeDot && s.type && s.type->kind == TypeKind::Classe) {
                        auto cit = dit->second.sema.classes.find(s.type->nom);
                        if (cit != dit->second.sema.classes.end()) {
                            for (const auto& f : cit->second.champs)
                                addItem(f.first, 5, f.second.type ? f.second.type->toString() : "auto", f.second.doc);
                            for (const auto& m : cit->second.methodes)
                                addItem(m.first, 2, m.second.type ? m.second.type->toString() : "fonction", m.second.doc);
                        }
                    }
                }
                auto mit = stdMods.find(targetMod);
                if (mit != stdMods.end()) {
                    for (const auto& sym : mit->second) {
                        addItem(sym.nom, sym.kind == SymbolKind::Constante ? 21 : 3,
                                sym.type ? sym.type->toString() : "", sym.doc);
                    }
                }
                auto umit = dit->second.sema.modulesExports.find(targetMod);
                if (umit != dit->second.sema.modulesExports.end() && mit == stdMods.end()) {
                    for (const auto& kv : umit->second) {
                        addItem(kv.first, kv.second.kind == SymbolKind::Fonction ? 3 : 6,
                                kv.second.type ? kv.second.type->toString() : "", kv.second.doc);
                    }
                }
                // Smart suggestions for 3D scene/object variables when `graphique3d` is imported
                if (items.arr.empty() && dit->second.text.find("importer graphique3d") != std::string::npos) {
                    static const std::vector<std::pair<std::string, std::string>> methods3d = {
                        {"creer_camera", "Crée une caméra perspective (fov, proche, lointain)."},
                        {"creer_lumiere", "Ajoute une lumière (directionnelle, ponctuelle, ambiante)."},
                        {"creer_cube", "Crée un cube 3D dans la scène."},
                        {"creer_sphere", "Crée une sphère 3D."},
                        {"creer_plan", "Crée un plan horizontal 3D."},
                        {"creer_cylindre", "Crée un cylindre 3D."},
                        {"creer_particules", "Crée un système de particules 3D."},
                        {"charger_modele", "Charge un maillage .obj, .gltf ou .glb."},
                        {"ajouter", "Ajoute un objet ou une lumière à la scène."},
                        {"definir_position", "Positionne l'objet (x, y, z)."},
                        {"definir_rotation", "Définit la rotation en degrés (rx, ry, rz)."},
                        {"definir_echelle", "Définit l'échelle (sx, sy, sz)."},
                        {"definir_couleur", "Définit la couleur hexadécimale ('#579BFF')."},
                        {"definir_materiau", "Configure brillance, metallicite, rugosite, opacite."},
                        {"definir_texture", "Applique une image PNG/JPG comme texture."},
                        {"animer_rotation", "Anime la rotation par seconde (vx, vy, vz)."},
                        {"quand_mise_a_jour", "Callback exécuté à chaque frame (dt)."},
                        {"avancer", "Fait avancer la simulation de dt secondes."},
                        {"capturer_image", "Rend et exporte la scène en PNG."},
                        {"lancer", "Ouvre la fenêtre OpenGL 3D interactive."}
                    };
                    for (const auto& m3 : methods3d) addItem(m3.first, 2, "Méthode 3D HEXAL", m3.second);
                }
                // Smart suggestions for REST server app when `serveur` is imported
                if (items.arr.empty() && dit->second.text.find("importer serveur") != std::string::npos) {
                    static const std::vector<std::pair<std::string, std::string>> srvMethods = {
                        {"route", "Déclare une route HTTP (chemin, methode, gestionnaire)."},
                        {"get", "Déclare une route GET."},
                        {"post", "Déclare une route POST."},
                        {"put", "Déclare une route PUT."},
                        {"patch", "Déclare une route PATCH."},
                        {"supprimer", "Déclare une route DELETE."},
                        {"utiliser", "Ajoute un middleware (req, suivant)."},
                        {"gestionnaire_erreur", "Définit le gestionnaire d'erreurs global."},
                        {"ecouter", "Démarre le serveur sur un port TCP (non bloquant si port=0)."},
                        {"lancer", "Démarre la boucle du serveur HTTP."},
                        {"servir_une", "Traite une requête HTTP entrante."},
                        {"fermer", "Ferme proprement le serveur HTTP."}
                    };
                    for (const auto& sm : srvMethods) addItem(sm.first, 2, "Méthode Serveur REST", sm.second);
                }
                // Smart suggestions for Qt 6 UI widget variables when `interface` is imported
                if (items.arr.empty() && dit->second.text.find("importer interface") != std::string::npos) {
                    static const std::vector<std::pair<std::string, std::string>> uiMethods = {
                        {"ajouter", "Ajoute un composant enfant au conteneur/layout."},
                        {"ajouter_grille", "Ajoute un composant dans une grille (composant, ligne, colonne)."},
                        {"quand_clique", "Connecte un callback au clic du bouton."},
                        {"quand_change", "Connecte un callback au changement de valeur/texte."},
                        {"quand_selectionne", "Connecte un callback à la sélection d'un élément."},
                        {"animer", "Anime une propriété (opacite, largeur, hauteur, x, y, zoom, couleur_fond)."},
                        {"definir_texte", "Modifie le texte affiché par le composant."},
                        {"obtenir_texte", "Lit le texte actuel du composant."},
                        {"definir_valeur", "Définit la valeur numérique/booléenne du composant."},
                        {"obtenir_valeur", "Lit la valeur actuelle du composant."},
                        {"definir_style", "Applique une feuille de style QSS au composant."},
                        {"definir_theme", "Applique un thème ('sombre', 'clair' ou dictionnaire)."},
                        {"definir_ombre", "Ajoute un effet d'ombre portée."},
                        {"definir_opacite", "Modifie l'opacité (0.0 à 1.0)."},
                        {"raccourci", "Ajoute un raccourci clavier (ex: 'Ctrl+S', fn)."},
                        {"afficher", "Affiche le composant ou la fenêtre."},
                        {"cacher", "Cache le composant ou la fenêtre."},
                        {"fermer", "Ferme la fenêtre."}
                    };
                    for (const auto& um : uiMethods) addItem(um.first, 2, "Méthode Qt 6 HEXAL", um.second);
                }
            } else {
                for (const auto& kw : keywordDocs()) addItem(kw.first, 14, "Mot-clé HEXAL", kw.second);
                const char* types[] = {"entier","decimal","nombre","texte","booleen","liste","dictionnaire","tuple","ensemble","nul","auto"};
                for (const char* t : types) addItem(t, 25, "Type HEXAL", std::string("Type de données ") + t);
                if (dit != docs.end()) {
                    std::unordered_set<std::string> seen;
                    for (const auto& s : dit->second.sema.symboles) {
                        if (seen.insert(s.nom).second) {
                            int k = s.kind == SymbolKind::Fonction ? 3 : (s.kind == SymbolKind::Classe ? 7 : 6);
                            addItem(s.nom, k, s.type ? s.type->toString() : "auto", s.doc);
                        }
                    }
                }
            }
            reply(std::move(items));
        } else if (method == "textDocument/hover" && params) {
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            int line0 = params->get("position") && params->get("position")->get("line") ? params->get("position")->get("line")->asInt() : 0;
            int col0 = params->get("position") && params->get("position")->get("character") ? params->get("position")->get("character")->asInt() : 0;
            auto dit = docs.find(uri);
            if (dit == docs.end()) { reply(JVal::makeNull()); continue; }
            std::string beforeDot;
            std::string word = wordAtPos(dit->second.text, line0, col0, beforeDot);
            std::string md;
            for (const auto& r : dit->second.sema.references) {
                if (r.useLoc.ligne == line0 + 1 && r.nom == word) {
                    md = "```hexal\n" + r.nom + ": " + (r.type ? r.type->toString() : "auto") + "\n```";
                    if (!r.doc.empty()) md += "\n\n" + r.doc;
                    break;
                }
            }
            if (md.empty()) {
                for (const auto& s : dit->second.sema.symboles) {
                    if (s.nom == word) {
                        md = "```hexal\n" + s.nom + ": " + (s.type ? s.type->toString() : "auto") + "\n```";
                        if (!s.doc.empty()) md += "\n\n" + s.doc;
                        break;
                    }
                }
            }
            if (md.empty()) {
                for (const auto& kw : keywordDocs()) {
                    if (kw.first == word) { md = "**" + kw.first + "** — " + kw.second; break; }
                }
            }
            if (md.empty()) {
                reply(JVal::makeNull());
            } else {
                JVal hv = JVal::makeObj();
                JVal ct = JVal::makeObj();
                ct.obj["kind"] = JVal::makeStr("markdown");
                ct.obj["value"] = JVal::makeStr(md);
                hv.obj["contents"] = std::move(ct);
                reply(std::move(hv));
            }
        } else if (method == "textDocument/definition" && params) {
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            int line0 = params->get("position") && params->get("position")->get("line") ? params->get("position")->get("line")->asInt() : 0;
            int col0 = params->get("position") && params->get("position")->get("character") ? params->get("position")->get("character")->asInt() : 0;
            auto dit = docs.find(uri);
            if (dit == docs.end()) { reply(JVal::makeNull()); continue; }
            std::string beforeDot;
            std::string word = wordAtPos(dit->second.text, line0, col0, beforeDot);
            JVal loc = JVal::makeNull();
            for (const auto& r : dit->second.sema.references) {
                if (r.nom == word && r.useLoc.ligne == line0 + 1 && !r.defLoc.fichier.empty()) {
                    loc = JVal::makeObj();
                    loc.obj["uri"] = JVal::makeStr(pathToUri(r.defLoc.fichier));
                    loc.obj["range"] = makeRange(r.defLoc.ligne, r.defLoc.colonne, r.defLoc.finLigne, r.defLoc.finColonne);
                    break;
                }
            }
            if (loc.kind == JVal::Null) {
                for (const auto& s : dit->second.sema.symboles) {
                    if (s.nom == word && !s.defLoc.fichier.empty()) {
                        loc = JVal::makeObj();
                        loc.obj["uri"] = JVal::makeStr(pathToUri(s.defLoc.fichier));
                        loc.obj["range"] = makeRange(s.defLoc.ligne, s.defLoc.colonne, s.defLoc.finLigne, s.defLoc.finColonne);
                        break;
                    }
                }
            }
            reply(std::move(loc));
        } else if (method == "textDocument/references" && params) {
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            int line0 = params->get("position") && params->get("position")->get("line") ? params->get("position")->get("line")->asInt() : 0;
            int col0 = params->get("position") && params->get("position")->get("character") ? params->get("position")->get("character")->asInt() : 0;
            JVal arr = JVal::makeArr();
            auto dit = docs.find(uri);
            if (dit != docs.end()) {
                std::string beforeDot;
                std::string word = wordAtPos(dit->second.text, line0, col0, beforeDot);
                for (const auto& s : dit->second.sema.symboles) {
                    if (s.nom == word && !s.defLoc.fichier.empty()) {
                        JVal l = JVal::makeObj();
                        l.obj["uri"] = JVal::makeStr(pathToUri(s.defLoc.fichier));
                        l.obj["range"] = makeRange(s.defLoc.ligne, s.defLoc.colonne, s.defLoc.ligne, s.defLoc.colonne + static_cast<int>(word.size()));
                        arr.arr.push_back(std::move(l));
                    }
                }
                for (const auto& r : dit->second.sema.references) {
                    if (r.nom == word && !r.useLoc.fichier.empty()) {
                        JVal l = JVal::makeObj();
                        l.obj["uri"] = JVal::makeStr(pathToUri(r.useLoc.fichier));
                        l.obj["range"] = makeRange(r.useLoc.ligne, r.useLoc.colonne, r.useLoc.ligne, r.useLoc.colonne + static_cast<int>(word.size()));
                        arr.arr.push_back(std::move(l));
                    }
                }
            }
            reply(std::move(arr));
        } else if (method == "textDocument/rename" && params) {
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            int line0 = params->get("position") && params->get("position")->get("line") ? params->get("position")->get("line")->asInt() : 0;
            int col0 = params->get("position") && params->get("position")->get("character") ? params->get("position")->get("character")->asInt() : 0;
            std::string newName = params->get("newName") ? params->get("newName")->asStr() : "";
            auto dit = docs.find(uri);
            if (dit == docs.end() || newName.empty()) { reply(JVal::makeNull()); continue; }
            std::string beforeDot;
            std::string word = wordAtPos(dit->second.text, line0, col0, beforeDot);
            JVal edits = JVal::makeArr();
            Lexer lex(dit->second.text, dit->second.path);
            DiagnosticList ignore;
            for (const auto& tok : lex.analyser(&ignore)) {
                if (tok.kind == TokenKind::Ident && tok.texte == word) {
                    JVal te = JVal::makeObj();
                    te.obj["range"] = makeRange(tok.loc.ligne, tok.loc.colonne, tok.loc.finLigne, tok.loc.finColonne);
                    te.obj["newText"] = JVal::makeStr(newName);
                    edits.arr.push_back(std::move(te));
                }
            }
            JVal changes = JVal::makeObj();
            changes.obj[uri] = std::move(edits);
            JVal we = JVal::makeObj();
            we.obj["changes"] = std::move(changes);
            reply(std::move(we));
        } else if (method == "textDocument/documentSymbol" && params) {
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            JVal arr = JVal::makeArr();
            auto dit = docs.find(uri);
            if (dit != docs.end()) {
                for (const auto& s : dit->second.sema.symboles) {
                    if (s.defLoc.fichier != dit->second.path) continue;
                    JVal ds = JVal::makeObj();
                    ds.obj["name"] = JVal::makeStr(s.nom);
                    ds.obj["detail"] = JVal::makeStr(s.type ? s.type->toString() : "");
                    int sk = 13; // Variable
                    if (s.kind == SymbolKind::Fonction) sk = 12;
                    else if (s.kind == SymbolKind::Classe) sk = 5;
                    else if (s.kind == SymbolKind::Structure) sk = 23;
                    else if (s.kind == SymbolKind::Interface) sk = 11;
                    else if (s.kind == SymbolKind::Enumeration) sk = 10;
                    else if (s.kind == SymbolKind::Constante) sk = 14;
                    ds.obj["kind"] = JVal::makeNum(sk);
                    auto rng = makeRange(s.defLoc.ligne, s.defLoc.colonne, s.defLoc.finLigne, s.defLoc.finColonne);
                    ds.obj["range"] = rng;
                    ds.obj["selectionRange"] = rng;
                    arr.arr.push_back(std::move(ds));
                }
            }
            reply(std::move(arr));
        } else if (method == "textDocument/formatting" && params) {
            std::string uri = params->get("textDocument") && params->get("textDocument")->get("uri")
                ? params->get("textDocument")->get("uri")->asStr() : "";
            JVal edits = JVal::makeArr();
            auto dit = docs.find(uri);
            if (dit != docs.end()) {
                std::string formatted = formaterSourceHexal(dit->second.text);
                int lines = 1 + static_cast<int>(std::count(dit->second.text.begin(), dit->second.text.end(), '\n'));
                JVal te = JVal::makeObj();
                te.obj["range"] = makeRange(1, 1, lines + 1, 1);
                te.obj["newText"] = JVal::makeStr(formatted);
                edits.arr.push_back(std::move(te));
            }
            reply(std::move(edits));
        } else if (id) {
            reply(JVal::makeNull());
        }
    }
    return 0;
}

} // namespace hexal
