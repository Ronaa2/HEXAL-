#include "ai/ecosystem_tools.hpp"
#include "common/diagnostic.hpp"
#include "common/hx_version.hpp"
#include "lexer/lexer.hpp"
#include "parser/ast.hpp"
#include "parser/parser.hpp"
#include "sema/modules.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>

namespace fs = std::filesystem;

namespace hexal {

namespace {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string unquote(const std::string& s) {
    std::string t = trim(s);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

std::string htmlEscape(const std::string& s) {
    std::string r;
    r.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': r += "&amp;"; break;
            case '<': r += "&lt;"; break;
            case '>': r += "&gt;"; break;
            case '"': r += "&quot;"; break;
            default: r.push_back(c); break;
        }
    }
    return r;
}

std::string sanitizeIdent(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') r.push_back(c);
        else r.push_back('_');
    }
    if (r.empty() || std::isdigit(static_cast<unsigned char>(r[0]))) r = "op_" + r;
    // Collapse repeated underscores
    std::string clean;
    for (char c : r) {
        if (c == '_' && !clean.empty() && clean.back() == '_') continue;
        clean.push_back(c);
    }
    while (clean.size() > 1 && clean.back() == '_') clean.pop_back();
    return clean;
}

// ============================================================================
// Feature 10: Doc-Comment Extractor + Markdown & HTML Generator
// ============================================================================

struct DocItem {
    std::string genre; // fonction, classe, structure, interface, enumeration, type, constante, macro
    std::string nom;
    std::string signature;
    std::string doc;
    std::string exemple;
    std::vector<std::pair<std::string, std::string>> params;
    std::string retour;
    int ligne = 1;
};

struct DocModule {
    std::string nom;
    std::string cheminRel;
    std::string description;
    std::vector<DocItem> items;
};

void extractDocCommentAbove(const std::vector<std::string>& lines, int declLine1Based,
                            std::string& outDoc, std::string& outExemple) {
    std::vector<std::string> docLines;
    int idx = declLine1Based - 2; // 0-based line right before decl
    while (idx >= 0) {
        std::string t = trim(lines[static_cast<size_t>(idx)]);
        if (t.rfind("##", 0) == 0) {
            std::string body = t.substr(2);
            if (!body.empty() && body[0] == ' ') body.erase(body.begin());
            docLines.push_back(body);
            --idx;
        } else if (t.rfind("#", 0) == 0 && docLines.empty()) {
            // Single `#` comment fallback immediately preceding declaration
            std::string body = t.substr(1);
            if (!body.empty() && body[0] == ' ') body.erase(body.begin());
            docLines.push_back(body);
            --idx;
        } else {
            break;
        }
    }
    std::reverse(docLines.begin(), docLines.end());
    std::ostringstream dss, ess;
    bool inEx = false;
    for (const auto& l : docLines) {
        if (l.rfind("@exemple", 0) == 0) {
            inEx = true;
            std::string rest = trim(l.substr(8));
            if (!rest.empty()) ess << rest << "\n";
            continue;
        }
        if (inEx) ess << l << "\n";
        else {
            if (!dss.str().empty()) dss << "\n";
            dss << l;
        }
    }
    outDoc = dss.str();
    outExemple = ess.str();
}

std::string formatParamsSig(const std::vector<ParamDecl>& ps) {
    std::string s = "(";
    for (size_t i = 0; i < ps.size(); ++i) {
        if (i) s += ", ";
        s += ps[i].nom;
        if (!ps[i].type.estVide()) s += ": " + ps[i].type.toString();
        if (ps[i].defaut) s += " = ...";
    }
    return s + ")";
}

DocModule parseDocModule(const fs::path& filePath, const fs::path& baseDir) {
    DocModule dm;
    std::error_code ec;
    dm.nom = filePath.stem().string();
    dm.cheminRel = fs::relative(filePath, baseDir, ec).generic_string();
    if (dm.cheminRel.empty()) dm.cheminRel = filePath.filename().string();

    std::ifstream in(filePath, std::ios::binary);
    if (!in) return dm;
    std::ostringstream ss; ss << in.rdbuf();
    std::string src = ss.str();

    std::vector<std::string> lines;
    {
        std::istringstream iss(src);
        std::string l;
        while (std::getline(iss, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
        }
    }

    // Extract top-of-file module description from leading `##` or `#` lines
    std::ostringstream modDesc;
    for (const auto& l : lines) {
        std::string t = trim(l);
        if (t.rfind("##", 0) == 0) {
            std::string b = t.substr(2);
            if (!b.empty() && b[0] == ' ') b.erase(b.begin());
            modDesc << b << "\n";
        } else if (t.rfind("#", 0) == 0) {
            std::string b = t.substr(1);
            if (!b.empty() && b[0] == ' ') b.erase(b.begin());
            modDesc << b << "\n";
        } else if (t.empty()) {
            if (!modDesc.str().empty()) break;
        } else {
            break;
        }
    }
    dm.description = trim(modDesc.str());

    DiagnosticList diags;
    Lexer lex(src, filePath.string());
    auto toks = lex.analyser(&diags);
    if (diags.contientErreurs()) return dm;
    Parser p(std::move(toks), filePath.string(), &diags);
    Programme prog = p.analyser();

    for (const auto& st : prog.instructions) {
        if (!st) continue;
        if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(st)) {
            if (fn->estPrive || (!fn->nom.empty() && fn->nom[0] == '_')) continue;
            DocItem it;
            it.genre = fn->estAsynchrone ? "fonction asynchrone" : "fonction";
            it.nom = fn->nom;
            it.ligne = fn->loc.ligne;
            it.retour = fn->typeRetour.estVide() ? "auto" : fn->typeRetour.toString();
            it.signature = (fn->estAsynchrone ? "asynchrone fonction " : "fonction ") + fn->nom +
                           formatParamsSig(fn->params) + " -> " + it.retour;
            for (const auto& pr : fn->params) {
                it.params.emplace_back(pr.nom, pr.type.estVide() ? "auto" : pr.type.toString());
            }
            extractDocCommentAbove(lines, fn->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(st)) {
            DocItem it;
            it.genre = "classe";
            it.nom = cl->nom;
            it.ligne = cl->loc.ligne;
            it.signature = "classe " + cl->nom + (cl->parent.empty() ? "" : (" herite " + cl->parent));
            for (const auto& ch : cl->champs) {
                if (!ch.estPrive) it.params.emplace_back("attribut " + ch.nom, ch.type.estVide() ? "auto" : ch.type.toString());
            }
            for (const auto& m : cl->methodes) {
                if (!m->estPrive) it.params.emplace_back("méthode " + m->nom + formatParamsSig(m->params), m->typeRetour.estVide() ? "auto" : m->typeRetour.toString());
            }
            extractDocCommentAbove(lines, cl->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto stc = std::dynamic_pointer_cast<StructureStmt>(st)) {
            DocItem it;
            it.genre = "structure";
            it.nom = stc->nom;
            it.ligne = stc->loc.ligne;
            it.signature = "structure " + stc->nom;
            for (const auto& ch : stc->champs) {
                if (!ch.estPrive) it.params.emplace_back(ch.nom, ch.type.estVide() ? "auto" : ch.type.toString());
            }
            extractDocCommentAbove(lines, stc->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto itf = std::dynamic_pointer_cast<InterfaceStmt>(st)) {
            DocItem it;
            it.genre = "interface";
            it.nom = itf->nom;
            it.ligne = itf->loc.ligne;
            it.signature = "interface " + itf->nom;
            for (const auto& m : itf->methodes) {
                it.params.emplace_back(m.nom + formatParamsSig(m.params), m.typeRetour.estVide() ? "auto" : m.typeRetour.toString());
            }
            extractDocCommentAbove(lines, itf->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto en = std::dynamic_pointer_cast<EnumerationStmt>(st)) {
            DocItem it;
            it.genre = "enumeration";
            it.nom = en->nom;
            it.ligne = en->loc.ligne;
            it.signature = "enumeration " + en->nom;
            for (const auto& v : en->variantes) {
                it.params.emplace_back(v.nom, v.champs.empty() ? "variante" : formatParamsSig(v.champs));
            }
            extractDocCommentAbove(lines, en->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto ta = std::dynamic_pointer_cast<TypeAliasStmt>(st)) {
            DocItem it;
            it.genre = "type";
            it.nom = ta->nom;
            it.ligne = ta->loc.ligne;
            it.signature = "type " + ta->nom + " = " + ta->cible.toString();
            extractDocCommentAbove(lines, ta->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto mac = std::dynamic_pointer_cast<MacroDeclStmt>(st)) {
            DocItem it;
            it.genre = "macro";
            it.nom = mac->nom;
            it.ligne = mac->loc.ligne;
            std::string ps = "(";
            for (size_t i = 0; i < mac->params.size(); ++i) { if (i) ps += ", "; ps += mac->params[i]; }
            ps += ")";
            it.signature = "macro " + mac->nom + ps;
            extractDocCommentAbove(lines, mac->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        } else if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(st)) {
            if (!vd->estConstante || vd->nom.empty() || vd->nom[0] == '_') continue;
            DocItem it;
            it.genre = "constante";
            it.nom = vd->nom;
            it.ligne = vd->loc.ligne;
            it.signature = "constante " + vd->nom + (vd->type.estVide() ? "" : (": " + vd->type.toString()));
            extractDocCommentAbove(lines, vd->loc.ligne, it.doc, it.exemple);
            dm.items.push_back(std::move(it));
        }
    }
    return dm;
}

const char* DOC_HTML_STYLE = R"CSS(
:root { --bg:#0f172a; --card:#1e293b; --border:#334155; --accent:#6366f1; --text:#e2e8f0; --muted:#94a3b8; }
body { margin:0; font-family:'Segoe UI',system-ui,sans-serif; background:var(--bg); color:var(--text); display:flex; min-height:100vh; }
nav { width:260px; background:#0b1120; border-right:1px solid var(--border); padding:24px; box-sizing:border-box; }
nav h2 { color:#a5b4fc; margin-top:0; font-size:18px; }
nav a { display:block; color:var(--text); text-decoration:none; padding:6px 10px; border-radius:6px; margin:2px 0; }
nav a:hover { background:var(--card); color:#a5b4fc; }
main { flex:1; padding:36px 48px; max-width:960px; }
h1 { margin-top:0; color:#f8fafc; }
.badge { display:inline-block; font-size:12px; font-weight:600; padding:2px 8px; border-radius:999px; background:#312e81; color:#c7d2fe; margin-right:8px; text-transform:uppercase; }
.card { background:var(--card); border:1px solid var(--border); border-radius:12px; padding:18px 22px; margin:16px 0; }
pre { background:#020617; border:1px solid var(--border); border-radius:8px; padding:12px 14px; overflow-x:auto; color:#a5f3fc; }
table { width:100%; border-collapse:collapse; margin-top:10px; }
th,td { text-align:left; padding:8px 10px; border-bottom:1px solid var(--border); }
th { color:var(--muted); font-weight:600; }
.muted { color:var(--muted); }
)CSS";

// ============================================================================
// Feature 14: Lightweight JSON & YAML Parser for OpenAPI 3.0 / 3.1
// ============================================================================

struct OaVal {
    enum Kind { Null, Bool, Str, Num, Obj, Arr } kind = Null;
    std::string str;
    bool b = false;
    double num = 0.0;
    std::map<std::string, OaVal> obj;
    std::vector<OaVal> arr;
};

struct OaJsonParser {
    const std::string& s;
    size_t p = 0;
    void ws() { while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p; }
    std::string str() {
        std::string r;
        if (p >= s.size() || s[p] != '"') return r;
        ++p;
        while (p < s.size() && s[p] != '"') {
            if (s[p] == '\\' && p + 1 < s.size()) {
                ++p;
                switch (s[p]) {
                    case 'n': r.push_back('\n'); break;
                    case 't': r.push_back('\t'); break;
                    case '"': r.push_back('"'); break;
                    case '\\': r.push_back('\\'); break;
                    default: r.push_back(s[p]); break;
                }
                ++p;
            } else r.push_back(s[p++]);
        }
        if (p < s.size() && s[p] == '"') ++p;
        return r;
    }
    OaVal parse() {
        ws();
        OaVal v;
        if (p >= s.size()) return v;
        if (s[p] == '"') { v.kind = OaVal::Str; v.str = str(); return v; }
        if (s[p] == '{') {
            v.kind = OaVal::Obj; ++p; ws();
            while (p < s.size() && s[p] != '}') {
                ws(); std::string k = str(); ws();
                if (p < s.size() && s[p] == ':') ++p;
                v.obj[k] = parse();
                ws(); if (p < s.size() && s[p] == ',') ++p;
                ws();
            }
            if (p < s.size() && s[p] == '}') ++p;
            return v;
        }
        if (s[p] == '[') {
            v.kind = OaVal::Arr; ++p; ws();
            while (p < s.size() && s[p] != ']') {
                v.arr.push_back(parse());
                ws(); if (p < s.size() && s[p] == ',') ++p;
                ws();
            }
            if (p < s.size() && s[p] == ']') ++p;
            return v;
        }
        if (s.compare(p, 4, "true") == 0) { v.kind = OaVal::Bool; v.b = true; p += 4; return v; }
        if (s.compare(p, 5, "false") == 0) { v.kind = OaVal::Bool; v.b = false; p += 5; return v; }
        if (s.compare(p, 4, "null") == 0) { v.kind = OaVal::Null; p += 4; return v; }
        size_t st = p;
        while (p < s.size() && !std::isspace(static_cast<unsigned char>(s[p])) && s[p] != ',' && s[p] != '}' && s[p] != ']') ++p;
        v.kind = OaVal::Str; v.str = s.substr(st, p - st);
        return v;
    }
};

struct YamlLine {
    int indent = 0;
    std::string content;
};

OaVal parseYamlScalar(const std::string& raw) {
    std::string t = trim(raw);
    OaVal v;
    if (t.empty() || t == "null" || t == "~") { v.kind = OaVal::Null; return v; }
    if (t == "true") { v.kind = OaVal::Bool; v.b = true; return v; }
    if (t == "false") { v.kind = OaVal::Bool; v.b = false; return v; }
    if (t.front() == '[' && t.back() == ']') {
        v.kind = OaVal::Arr;
        std::istringstream iss(t.substr(1, t.size() - 2));
        std::string part;
        while (std::getline(iss, part, ',')) {
            std::string pt = trim(part);
            if (!pt.empty()) v.arr.push_back(parseYamlScalar(pt));
        }
        return v;
    }
    v.kind = OaVal::Str;
    v.str = unquote(t);
    return v;
}

OaVal parseYamlBlock(const std::vector<YamlLine>& lines, size_t& idx, int minIndent) {
    if (idx >= lines.size() || lines[idx].indent < minIndent) return OaVal{};
    int baseIndent = lines[idx].indent;
    bool isSeq = lines[idx].content.rfind("- ", 0) == 0 || lines[idx].content == "-";

    if (isSeq) {
        OaVal arr; arr.kind = OaVal::Arr;
        while (idx < lines.size() && lines[idx].indent == baseIndent &&
               (lines[idx].content.rfind("- ", 0) == 0 || lines[idx].content == "-")) {
            std::string rest = lines[idx].content.size() > 2 ? trim(lines[idx].content.substr(2)) : "";
            ++idx;
            if (rest.empty()) {
                arr.arr.push_back(parseYamlBlock(lines, idx, baseIndent + 1));
            } else {
                // Inline key: val inside sequence item (e.g. `- url: http://...` or `- name: id`)
                size_t col = rest.find(':');
                bool hasKeyVal = (col != std::string::npos &&
                                  (col + 1 == rest.size() || rest[col + 1] == ' ') &&
                                  rest.rfind("http://", 0) != 0 && rest.rfind("https://", 0) != 0);
                if (hasKeyVal) {
                    OaVal item; item.kind = OaVal::Obj;
                    std::string k = unquote(trim(rest.substr(0, col)));
                    std::string valPart = trim(rest.substr(col + 1));
                    if (valPart.empty()) item.obj[k] = parseYamlBlock(lines, idx, baseIndent + 2);
                    else item.obj[k] = parseYamlScalar(valPart);
                    // Read sibling properties indented under this sequence item
                    while (idx < lines.size() && lines[idx].indent > baseIndent) {
                        const std::string& sl = lines[idx].content;
                        size_t sc = sl.find(':');
                        if (sc == std::string::npos) { ++idx; continue; }
                        std::string sk = unquote(trim(sl.substr(0, sc)));
                        std::string sv = trim(sl.substr(sc + 1));
                        int childInd = lines[idx].indent;
                        ++idx;
                        if (sv.empty()) item.obj[sk] = parseYamlBlock(lines, idx, childInd + 1);
                        else item.obj[sk] = parseYamlScalar(sv);
                    }
                    arr.arr.push_back(std::move(item));
                } else {
                    arr.arr.push_back(parseYamlScalar(rest));
                }
            }
        }
        return arr;
    }

    OaVal obj; obj.kind = OaVal::Obj;
    while (idx < lines.size() && lines[idx].indent == baseIndent) {
        const std::string& content = lines[idx].content;
        if (content.rfind("- ", 0) == 0) break;
        size_t col = std::string::npos;
        bool inQ = false; char qCh = 0;
        for (size_t i = 0; i < content.size(); ++i) {
            char c = content[i];
            if (!inQ && (c == '"' || c == '\'')) { inQ = true; qCh = c; }
            else if (inQ && c == qCh) inQ = false;
            else if (!inQ && c == ':' && (i + 1 == content.size() || content[i + 1] == ' ')) {
                col = i; break;
            }
        }
        if (col == std::string::npos) { ++idx; continue; }
        std::string k = unquote(trim(content.substr(0, col)));
        std::string valPart = trim(content.substr(col + 1));
        ++idx;
        if (valPart.empty()) {
            obj.obj[k] = parseYamlBlock(lines, idx, baseIndent + 1);
        } else {
            obj.obj[k] = parseYamlScalar(valPart);
        }
    }
    return obj;
}

OaVal parseOpenApiSpec(const std::string& raw) {
    std::string t = trim(raw);
    if (!t.empty() && t.front() == '{') {
        OaJsonParser jp{t, 0};
        return jp.parse();
    }
    std::vector<YamlLine> lines;
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // Strip comments outside quotes
        bool inQ = false; char qCh = 0;
        for (size_t i = 0; i < line.size(); ++i) {
            if (!inQ && (line[i] == '"' || line[i] == '\'')) { inQ = true; qCh = line[i]; }
            else if (inQ && line[i] == qCh) inQ = false;
            else if (!inQ && line[i] == '#' && (i == 0 || line[i - 1] == ' ')) { line.resize(i); break; }
        }
        int ind = 0;
        while (ind < static_cast<int>(line.size()) && line[static_cast<size_t>(ind)] == ' ') ++ind;
        std::string c = trim(line);
        if (c.empty() || c == "---") continue;
        lines.push_back({ind, c});
    }
    size_t idx = 0;
    return parseYamlBlock(lines, idx, 0);
}

std::string oaTypeToHexal(const std::string& oaType) {
    if (oaType == "integer") return "entier";
    if (oaType == "number") return "decimal";
    if (oaType == "boolean") return "booleen";
    if (oaType == "string") return "texte";
    if (oaType == "array") return "liste";
    if (oaType == "object") return "dictionnaire";
    return "auto";
}

} // namespace

// ============================================================================
// Feature 10 Implementation
// ============================================================================

bool genererDocumentationProjet(const fs::path& sourcePath, const fs::path& sortieDir, std::string& rapport) {
    std::error_code ec;
    std::vector<fs::path> hexFiles;
    fs::path baseDir = sourcePath;
    if (fs::is_regular_file(sourcePath, ec)) {
        hexFiles.push_back(sourcePath);
        baseDir = sourcePath.parent_path();
    } else if (fs::is_directory(sourcePath, ec)) {
        for (auto it = fs::recursive_directory_iterator(sourcePath, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            std::string g = it->path().generic_string();
            if (g.find("/build/") != std::string::npos || g.find("/dist/") != std::string::npos ||
                g.find("/.git/") != std::string::npos || g.find("/paquets_hexal/") != std::string::npos) continue;
            if (it->is_regular_file(ec) && it->path().extension() == ".hex") hexFiles.push_back(it->path());
        }
    } else {
        rapport = "Source introuvable pour la génération de documentation : " + sourcePath.string();
        return false;
    }
    std::sort(hexFiles.begin(), hexFiles.end());
    if (hexFiles.empty()) {
        rapport = "Aucun fichier .hex trouvé dans : " + sourcePath.string();
        return false;
    }

    fs::create_directories(sortieDir, ec);
    if (ec) { rapport = "Impossible de créer le dossier de sortie : " + sortieDir.string(); return false; }

    std::vector<DocModule> modules;
    size_t totalItems = 0;
    for (const auto& hf : hexFiles) {
        DocModule dm = parseDocModule(hf, baseDir);
        totalItems += dm.items.size();
        modules.push_back(std::move(dm));
    }

    // Build shared HTML sidebar
    std::ostringstream sidebar;
    sidebar << "<nav><h2>HEXAL 3.1 Docs</h2><a href=\"index.html\">Accueil</a>";
    for (const auto& m : modules) {
        std::string safe = sanitizeIdent(m.nom);
        sidebar << "<a href=\"" << safe << ".html\">" << htmlEscape(m.nom) << "</a>";
    }
    sidebar << "</nav>";

    // Write index.md & index.html
    {
        std::ofstream md(sortieDir / "index.md", std::ios::binary | std::ios::trunc);
        md << "# Documentation générée automatiquement (HEXAL " HEXAL_VERSION_STR ")\n\n"
           << "Modules analysés : **" << modules.size() << "** | Symboles publics : **" << totalItems << "**\n\n"
           << "| Module | Fichier | Symboles | Description |\n|---|---|---|---|\n";
        for (const auto& m : modules) {
            std::string safe = sanitizeIdent(m.nom);
            std::string firstLine = m.description.substr(0, m.description.find('\n'));
            md << "| [" << m.nom << "](" << safe << ".md) | `" << m.cheminRel << "` | "
               << m.items.size() << " | " << firstLine << " |\n";
        }
    }
    {
        std::ofstream html(sortieDir / "index.html", std::ios::binary | std::ios::trunc);
        html << "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
             << "<title>Documentation HEXAL " HEXAL_VERSION_STR "</title><style>" << DOC_HTML_STYLE << "</style></head><body>"
             << sidebar.str() << "<main><h1>Documentation du projet HEXAL</h1>"
             << "<p class=\"muted\">Générée automatiquement par HEXAL " HEXAL_VERSION_STR " — "
             << modules.size() << " module(s), " << totalItems << " symbole(s) public(s).</p>";
        for (const auto& m : modules) {
            std::string safe = sanitizeIdent(m.nom);
            html << "<div class=\"card\"><h3><a style=\"color:#a5b4fc\" href=\"" << safe << ".html\">"
                 << htmlEscape(m.nom) << "</a> <span class=\"muted\">(" << htmlEscape(m.cheminRel) << ")</span></h3>"
                 << "<p>" << htmlEscape(m.description.empty() ? "Module HEXAL." : m.description) << "</p>"
                 << "<span class=\"badge\">" << m.items.size() << " symbole(s)</span></div>";
        }
        html << "</main></body></html>\n";
    }

    // Write per-module Markdown & HTML
    for (const auto& m : modules) {
        std::string safe = sanitizeIdent(m.nom);
        {
            std::ofstream md(sortieDir / (safe + ".md"), std::ios::binary | std::ios::trunc);
            md << "# Module `" << m.nom << "`\n\n";
            md << "Fichier source : `" << m.cheminRel << "`\n\n";
            if (!m.description.empty()) md << m.description << "\n\n";
            for (const auto& it : m.items) {
                md << "## `" << it.nom << "` (" << it.genre << ")\n\n"
                   << "```hexal\n" << it.signature << "\n```\n\n";
                if (!it.doc.empty()) md << it.doc << "\n\n";
                if (!it.params.empty()) {
                    md << "| Membre / Paramètre | Type |\n|---|---|\n";
                    for (const auto& p : it.params) md << "| `" << p.first << "` | `" << p.second << "` |\n";
                    md << "\n";
                }
                if (!it.retour.empty()) md << "**Retour** : `" << it.retour << "`\n\n";
                if (!it.exemple.empty()) md << "**Exemple :**\n```hexal\n" << it.exemple << "```\n\n";
            }
        }
        {
            std::ofstream html(sortieDir / (safe + ".html"), std::ios::binary | std::ios::trunc);
            html << "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
                 << "<title>Module " << htmlEscape(m.nom) << " — HEXAL " HEXAL_VERSION_STR "</title>"
                 << "<style>" << DOC_HTML_STYLE << "</style></head><body>"
                 << sidebar.str() << "<main><h1>Module <code>" << htmlEscape(m.nom) << "</code></h1>"
                 << "<p class=\"muted\">Source : <code>" << htmlEscape(m.cheminRel) << "</code></p>";
            if (!m.description.empty()) html << "<p>" << htmlEscape(m.description) << "</p>";
            for (const auto& it : m.items) {
                html << "<div class=\"card\"><span class=\"badge\">" << htmlEscape(it.genre) << "</span>"
                     << "<strong>" << htmlEscape(it.nom) << "</strong> <span class=\"muted\">(ligne " << it.ligne << ")</span>"
                     << "<pre>" << htmlEscape(it.signature) << "</pre>";
                if (!it.doc.empty()) html << "<p>" << htmlEscape(it.doc) << "</p>";
                if (!it.params.empty()) {
                    html << "<table><tr><th>Paramètre / Membre</th><th>Type</th></tr>";
                    for (const auto& p : it.params) {
                        html << "<tr><td><code>" << htmlEscape(p.first) << "</code></td><td><code>"
                             << htmlEscape(p.second) << "</code></td></tr>";
                    }
                    html << "</table>";
                }
                if (!it.exemple.empty()) {
                    html << "<p><strong>Exemple :</strong></p><pre>" << htmlEscape(it.exemple) << "</pre>";
                }
                html << "</div>";
            }
            html << "</main></body></html>\n";
        }
    }

    rapport = "Documentation Markdown et HTML générée dans : " + sortieDir.string() +
              " (" + std::to_string(modules.size()) + " module(s), " + std::to_string(totalItems) + " symbole(s) public(s)).";
    return true;
}

// ============================================================================
// Feature 11 Implementation: Official Plugin Manager
// ============================================================================

bool PluginManifest::charger(const fs::path& tomlPath, PluginManifest& out, std::string& erreur) {
    std::ifstream f(tomlPath, std::ios::binary);
    if (!f) { erreur = "Manifeste plugin.toml introuvable : " + tomlPath.string(); return false; }
    out = PluginManifest{};
    std::string section, line;
    while (std::getline(f, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        line = trim(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            section = trim(line.substr(1, line.size() - 2));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq));
        std::string v = unquote(line.substr(eq + 1));
        if (section.empty() || section == "plugin") {
            if (k == "nom") out.nom = v;
            else if (k == "version") out.version = v;
            else if (k == "description") out.description = v;
            else if (k == "auteur") out.auteur = v;
            else if (k == "entree") out.entree = v;
            else if (k == "abi_min") { try { out.abiMin = std::stoi(v); } catch (...) {} }
        } else if (section == "permissions") {
            bool bv = (v == "true" || v == "vrai" || v == "1");
            if (k == "fichiers") out.permFichiers = bv;
            else if (k == "reseau") out.permReseau = bv;
            else if (k == "systeme") out.permSysteme = bv;
        } else if (section == "dependances") {
            out.dependances.emplace_back(k, v);
        }
    }
    if (out.nom.empty()) { erreur = "Le champ 'nom' est obligatoire dans [plugin] de plugin.toml."; return false; }
    return true;
}

fs::path PluginManager::dossierPluginsUtilisateur() {
    if (const char* overrideDir = std::getenv("HEXAL_PLUGINS_DIR"); overrideDir && *overrideDir) {
        return fs::u8path(overrideDir);
    }
    if (const char* localApp = std::getenv("LOCALAPPDATA"); localApp && *localApp) {
        return fs::u8path(localApp) / "HEXAL" / "plugins";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return fs::u8path(home) / ".hexal" / "plugins";
    }
    return fs::current_path() / "plugins_hexal";
}

bool PluginManager::creerPlugin(const fs::path& dossierCible, const std::string& nom, std::string& message) {
    if (nom.empty() || nom.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos) {
        message = "Nom de plugin invalide : utilisez lettres, chiffres, tirets ou soulignements.";
        return false;
    }
    std::error_code ec;
    fs::create_directories(dossierCible, ec);
    if (ec) { message = "Impossible de créer le dossier du plugin : " + ec.message(); return false; }
    {
        std::ofstream f(dossierCible / "plugin.toml", std::ios::binary | std::ios::trunc);
        f << "[plugin]\n"
          << "nom = \"" << nom << "\"\n"
          << "version = \"1.0.0\"\n"
          << "description = \"Plugin officiel HEXAL " HEXAL_VERSION_STR " : " << nom << "\"\n"
          << "auteur = \"Développeur HEXAL\"\n"
          << "abi_min = 200\n"
          << "entree = \"plugin.hex\"\n\n"
          << "[permissions]\n"
          << "fichiers = false\n"
          << "reseau = false\n"
          << "systeme = false\n\n"
          << "[dependances]\n";
    }
    {
        std::ofstream f(dossierCible / "plugin.hex", std::ios::binary | std::ios::trunc);
        f << "## Plugin HEXAL " HEXAL_VERSION_STR " : " << nom << "\n\n"
          << "## Renvoie les informations du plugin.\n"
          << "fonction infos_plugin() -> texte\n"
          << "    retourner \"Plugin " << nom << " v1.0.0 prêt\"\n"
          << "fin\n";
    }
    message = "Plugin HEXAL « " + nom + " » créé dans : " + dossierCible.string();
    return true;
}

bool PluginManager::installerPlugin(const fs::path& sourceDir, std::string& message) {
    std::error_code ec;
    fs::path tomlPath = sourceDir / "plugin.toml";
    PluginManifest man;
    if (!PluginManifest::charger(tomlPath, man, message)) return false;
    if (man.abiMin > 200) {
        message = "Plugin incompatible : requiert ABI >= " + std::to_string(man.abiMin) + " (HEXAL " HEXAL_VERSION_STR " fournit ABI 200).";
        return false;
    }
    if (!fs::is_regular_file(sourceDir / fs::u8path(man.entree), ec)) {
        message = "Point d'entrée du plugin introuvable : " + man.entree;
        return false;
    }

    fs::path store = dossierPluginsUtilisateur();
    fs::path dst = store / fs::u8path(man.nom);
    fs::remove_all(dst, ec);
    fs::create_directories(dst, ec);
    for (const auto& e : fs::recursive_directory_iterator(sourceDir, ec)) {
        auto rel = fs::relative(e.path(), sourceDir, ec);
        if (rel.empty()) continue;
        fs::path tgt = dst / rel;
        if (e.is_directory()) fs::create_directories(tgt, ec);
        else if (e.is_regular_file()) {
            fs::create_directories(tgt.parent_path(), ec);
            fs::copy_file(e.path(), tgt, fs::copy_options::overwrite_existing, ec);
        }
    }
    std::string sha = PackageManager::calculerSha256Dossier(dst);
    {
        std::ofstream hf(dst / ".sha256", std::ios::binary | std::ios::trunc);
        hf << sha << "\n";
    }
    message = "Plugin « " + man.nom + " » v" + man.version + " installé dans " + dst.string() +
              " (ABI=" + std::to_string(man.abiMin) + ", SHA-256=" + sha.substr(0, 12) + "...).";
    return true;
}

bool PluginManager::supprimerPlugin(const std::string& nom, std::string& message) {
    std::error_code ec;
    fs::path dst = dossierPluginsUtilisateur() / fs::u8path(nom);
    if (!fs::exists(dst, ec)) {
        message = "Plugin « " + nom + " » non installé dans " + dossierPluginsUtilisateur().string();
        return false;
    }
    fs::remove_all(dst, ec);
    if (ec) { message = "Impossible de supprimer le plugin : " + ec.message(); return false; }
    message = "Plugin « " + nom + " » désinstallé proprement.";
    return true;
}

std::string PluginManager::listerPlugins(bool asJson) {
    fs::path store = dossierPluginsUtilisateur();
    std::error_code ec;
    std::vector<PluginManifest> list;
    if (fs::is_directory(store, ec)) {
        for (const auto& e : fs::directory_iterator(store, ec)) {
            if (!e.is_directory(ec)) continue;
            PluginManifest man; std::string err;
            if (PluginManifest::charger(e.path() / "plugin.toml", man, err)) {
                man.sha256 = PackageManager::calculerSha256Dossier(e.path());
                list.push_back(std::move(man));
            }
        }
    }
    std::sort(list.begin(), list.end(), [](const PluginManifest& a, const PluginManifest& b) { return a.nom < b.nom; });
    std::ostringstream o;
    if (asJson) {
        o << "{\"schema_version\":\"" HEXAL_VERSION_STR "\",\"dossier\":\"" << jsonEscape(store.string()) << "\",\"plugins\":[";
        for (size_t i = 0; i < list.size(); ++i) {
            if (i) o << ",";
            const auto& p = list[i];
            o << "{\"nom\":\"" << jsonEscape(p.nom) << "\",\"version\":\"" << jsonEscape(p.version)
              << "\",\"abi_min\":" << p.abiMin << ",\"entree\":\"" << jsonEscape(p.entree)
              << "\",\"permissions\":{\"fichiers\":" << (p.permFichiers ? "true" : "false")
              << ",\"reseau\":" << (p.permReseau ? "true" : "false")
              << ",\"systeme\":" << (p.permSysteme ? "true" : "false") << "},"
              << "\"sha256\":\"" << jsonEscape(p.sha256) << "\"}";
        }
        o << "]}";
    } else {
        o << "=== PLUGINS HEXAL " HEXAL_VERSION_STR " (" << list.size() << ") ===\n";
        o << "Dossier utilisateur : " << store.string() << "\n";
        if (list.empty()) o << "  (Aucun plugin installé. Utilisez `hexal plugin installer <dossier>`.)\n";
        for (const auto& p : list) {
            o << "  • " << p.nom << " v" << p.version << " — " << p.description
              << " [permissions: fichiers=" << (p.permFichiers ? "oui" : "non")
              << ", reseau=" << (p.permReseau ? "oui" : "non")
              << ", systeme=" << (p.permSysteme ? "oui" : "non") << "]\n";
        }
    }
    return o.str();
}

bool PluginManager::inspecterPlugin(const std::string& nom, std::string& sortie, bool asJson) {
    fs::path dir = dossierPluginsUtilisateur() / fs::u8path(nom);
    PluginManifest p; std::string err;
    if (!PluginManifest::charger(dir / "plugin.toml", p, err)) { sortie = err; return false; }
    p.sha256 = PackageManager::calculerSha256Dossier(dir);
    std::ostringstream o;
    if (asJson) {
        o << "{\"nom\":\"" << jsonEscape(p.nom) << "\",\"version\":\"" << jsonEscape(p.version)
          << "\",\"description\":\"" << jsonEscape(p.description) << "\",\"auteur\":\"" << jsonEscape(p.auteur)
          << "\",\"abi_min\":" << p.abiMin << ",\"entree\":\"" << jsonEscape(p.entree)
          << "\",\"sha256\":\"" << jsonEscape(p.sha256) << "\"}";
    } else {
        o << "Plugin       : " << p.nom << " v" << p.version << "\n"
          << "Description  : " << p.description << "\n"
          << "Auteur       : " << p.auteur << "\n"
          << "ABI minimum  : " << p.abiMin << "\n"
          << "Point entrée : " << p.entree << "\n"
          << "Permissions  : fichiers=" << (p.permFichiers ? "oui" : "non")
          << ", reseau=" << (p.permReseau ? "oui" : "non")
          << ", systeme=" << (p.permSysteme ? "oui" : "non") << "\n"
          << "SHA-256      : " << p.sha256 << "\n";
    }
    sortie = o.str();
    return true;
}

// ============================================================================
// Feature 14 Implementation: OpenAPI 3.0 / 3.1 -> Typed HEXAL Client Generator
// ============================================================================

bool genererClientOpenApi(const fs::path& specPath, const fs::path& sortiePath, std::string& rapport) {
    std::ifstream f(specPath, std::ios::binary);
    if (!f) { rapport = "Spécification OpenAPI introuvable : " + specPath.string(); return false; }
    std::ostringstream ss; ss << f.rdbuf();
    OaVal doc = parseOpenApiSpec(ss.str());
    if (doc.kind != OaVal::Obj) {
        rapport = "Impossible d'analyser la spécification OpenAPI (format JSON ou YAML attendu).";
        return false;
    }

    // Verify OpenAPI version 3.0.x or 3.1.x
    std::string oaVer = doc.obj.count("openapi") ? doc.obj["openapi"].str : "";
    if (oaVer.rfind("3.0", 0) != 0 && oaVer.rfind("3.1", 0) != 0) {
        rapport = "Version OpenAPI non supportée : « " + (oaVer.empty() ? "absente" : oaVer) +
                  " ». Seules les spécifications OpenAPI 3.0.x et 3.1.x sont prises en charge.";
        return false;
    }

    std::string title = "ClientAPI";
    std::string apiVer = "1.0.0";
    if (doc.obj.count("info") && doc.obj["info"].kind == OaVal::Obj) {
        auto& info = doc.obj["info"].obj;
        if (info.count("title") && !info["title"].str.empty()) title = info["title"].str;
        if (info.count("version") && !info["version"].str.empty()) apiVer = info["version"].str;
    }
    std::string baseUrl = "http://127.0.0.1:8080";
    if (doc.obj.count("servers") && doc.obj["servers"].kind == OaVal::Arr && !doc.obj["servers"].arr.empty()) {
        const auto& s0 = doc.obj["servers"].arr[0];
        if (s0.kind == OaVal::Obj && s0.obj.count("url") && !s0.obj.at("url").str.empty()) {
            baseUrl = s0.obj.at("url").str;
        }
    }
    while (!baseUrl.empty() && baseUrl.back() == '/') baseUrl.pop_back();

    std::ostringstream code;
    code << "# ============================================================================\n"
         << "# Client API HEXAL généré automatiquement depuis OpenAPI " << oaVer << "\n"
         << "# API     : " << title << " (v" << apiVer << ")\n"
         << "# Source  : " << specPath.filename().string() << "\n"
         << "# ============================================================================\n\n"
         << "importer reseau\n"
         << "importer json\n\n";

    // Generate HEXAL structures for components.schemas
    int nbModels = 0;
    if (doc.obj.count("components") && doc.obj["components"].kind == OaVal::Obj &&
        doc.obj["components"].obj.count("schemas") && doc.obj["components"].obj["schemas"].kind == OaVal::Obj) {
        for (const auto& skv : doc.obj["components"].obj["schemas"].obj) {
            std::string sname = sanitizeIdent(skv.first);
            code << "## Modèle OpenAPI : " << skv.first << "\n"
                 << "structure " << sname << "\n";
            if (skv.second.kind == OaVal::Obj && skv.second.obj.count("properties") &&
                skv.second.obj.at("properties").kind == OaVal::Obj) {
                for (const auto& pkv : skv.second.obj.at("properties").obj) {
                    std::string ptype = "auto";
                    if (pkv.second.kind == OaVal::Obj && pkv.second.obj.count("type")) {
                        ptype = oaTypeToHexal(pkv.second.obj.at("type").str);
                    }
                    code << "    " << sanitizeIdent(pkv.first) << ": " << ptype << "\n";
                }
            }
            code << "fin\n\n";
            ++nbModels;
        }
    }

    // Generate client class with typed endpoint methods returning Resultat
    std::string clsName = "Client" + sanitizeIdent(title);
    code << "## Client HTTP typé pour « " << title << " ».\n"
         << "classe " << clsName << "\n"
         << "    url_base: texte\n"
         << "    entetes_defaut: dictionnaire\n\n"
         << "    constructeur(url_base: texte = \"" << baseUrl << "\", jeton: texte = \"\")\n"
         << "        si url_base == nul ou longueur(url_base) == 0 alors\n"
         << "            moi.url_base = \"" << baseUrl << "\"\n"
         << "        sinon\n"
         << "            moi.url_base = url_base\n"
         << "        fin\n"
         << "        moi.entetes_defaut = {}\n"
         << "        si jeton != nul et longueur(jeton) > 0 alors\n"
         << "            moi.entetes_defaut[\"Authorization\"] = \"Bearer \" + jeton\n"
         << "        fin\n"
         << "    fin\n\n";

    int nbOps = 0;
    if (doc.obj.count("paths") && doc.obj["paths"].kind == OaVal::Obj) {
        for (const auto& pkv : doc.obj["paths"].obj) {
            const std::string& path = pkv.first;
            if (pkv.second.kind != OaVal::Obj) continue;
            for (const auto& mkv : pkv.second.obj) {
                std::string meth = mkv.first;
                std::string lowM = meth;
                for (auto& c : lowM) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (lowM != "get" && lowM != "post" && lowM != "put" && lowM != "patch" && lowM != "delete") continue;

                std::string opId;
                std::string summary;
                bool hasBody = (lowM == "post" || lowM == "put" || lowM == "patch");
                if (mkv.second.kind == OaVal::Obj) {
                    if (mkv.second.obj.count("operationId")) opId = mkv.second.obj.at("operationId").str;
                    if (mkv.second.obj.count("summary")) summary = mkv.second.obj.at("summary").str;
                    if (mkv.second.obj.count("requestBody")) hasBody = true;
                }
                std::string fnName = opId.empty() ? sanitizeIdent(lowM + "_" + path) : sanitizeIdent(opId);

                // Extract path parameters `{param}`
                std::vector<std::string> pathParams;
                for (size_t i = 0; i < path.size(); ++i) {
                    if (path[i] == '{') {
                        size_t end = path.find('}', i + 1);
                        if (end != std::string::npos) {
                            pathParams.push_back(sanitizeIdent(path.substr(i + 1, end - i - 1)));
                            i = end;
                        }
                    }
                }

                // Build method signature
                if (!summary.empty()) code << "    ## " << summary << " (" << lowM << " " << path << ")\n";
                else code << "    ## Appel " << lowM << " " << path << "\n";
                code << "    fonction " << fnName << "(";
                bool firstArg = true;
                for (const auto& pp : pathParams) {
                    if (!firstArg) code << ", ";
                    code << pp << ": texte";
                    firstArg = false;
                }
                if (hasBody) {
                    if (!firstArg) code << ", ";
                    code << "corps: dictionnaire = {}";
                    firstArg = false;
                }
                code << ") -> Resultat<auto, texte>\n";

                // Build URL expression
                std::string urlExpr = "moi.url_base + \"" + path + "\"";
                for (const auto& pp : pathParams) {
                    std::string placeholder = "{" + pp + "}";
                    size_t pos = urlExpr.find(placeholder);
                    if (pos != std::string::npos) {
                        urlExpr = urlExpr.substr(0, pos) + "\" + texte(" + pp + ") + \"" + urlExpr.substr(pos + placeholder.size());
                    }
                }
                code << "        variable url = " << urlExpr << "\n";
                std::string hexMethod = (lowM == "delete") ? "supprimer" : lowM;
                if (hasBody) {
                    code << "        variable rep = reseau." << hexMethod << "(url, json = corps, entetes = moi.entetes_defaut)\n";
                } else {
                    code << "        variable rep = reseau." << hexMethod << "(url, entetes = moi.entetes_defaut)\n";
                }
                code << "        si rep[\"succes\"] alors\n"
                     << "            essayer\n"
                     << "                retourner Succes(json.analyser(rep[\"corps\"]))\n"
                     << "            attraper _\n"
                     << "                retourner Succes(rep[\"corps\"])\n"
                     << "            fin\n"
                     << "        fin\n"
                     << "        retourner Echec(\"HTTP \" + texte(rep[\"statut\"]) + \" : \" + texte(rep[\"erreur\"]))\n"
                     << "    fin\n\n";
                ++nbOps;
            }
        }
    }
    code << "fin\n";

    std::error_code ec;
    if (sortiePath.has_parent_path()) fs::create_directories(sortiePath.parent_path(), ec);
    std::ofstream out(sortiePath, std::ios::binary | std::ios::trunc);
    if (!out) { rapport = "Impossible d'écrire le client généré : " + sortiePath.string(); return false; }
    out << code.str();

    rapport = "Client HEXAL généré avec succès dans : " + sortiePath.string() +
              " (OpenAPI " + oaVer + ", " + std::to_string(nbModels) + " modèle(s), " +
              std::to_string(nbOps) + " opération(s), classe `" + clsName + "`).";
    return true;
}

} // namespace hexal
