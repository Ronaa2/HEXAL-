// ============================================================================
// HEXAL 3.1.0 — Modules standard avancés :
//   1. `evenements`    — Bus d'événements natif typé, thread-safe (console & Qt 6)
//   2. `configuration` — TOML, JSON, surcharges ENV, profils dev/prod, schémas
//   3. `serialisation` — JSON, TOML, format binaire versionné HXB1 + CRC32
// ============================================================================

#include "runtime/hx_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace {

static void add_fn(HxObject* mod, const std::string& name,
                   std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> fn) {
    mod->fields[name] = hx_native_fn_new(mod->class_name + "." + name, std::move(fn));
    mod->field_order.push_back(name);
}

static std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

static std::string toUpperAscii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

static bool matchesTypeName(const HxVal& v, const std::string& expected) {
    if (expected.empty() || expected == "auto" || expected == "tout") return true;
    if (expected == "nul") return v.kind == HX_NUL;
    if (expected == "booleen" || expected == "bool") return v.kind == HX_BOOL;
    if (expected == "entier" || expected == "int") return v.kind == HX_ENTIER;
    if (expected == "decimal" || expected == "flottant") return v.kind == HX_DECIMAL || v.kind == HX_ENTIER;
    if (expected == "nombre") return v.kind == HX_ENTIER || v.kind == HX_DECIMAL;
    if (expected == "texte" || expected == "chaine") return v.kind == HX_TEXTE;
    if (expected == "liste") return v.kind == HX_LISTE;
    if (expected == "dictionnaire" || expected == "dico") return v.kind == HX_DICO;
    if (expected == "tuple") return v.kind == HX_TUPLE;
    if (expected == "ensemble") return v.kind == HX_ENSEMBLE;
    return hx_type_name(v) == expected;
}

// ============================================================================
// 1. Native Event System (`evenements`)
// ============================================================================

struct HxEventListener {
    int64_t id = 0;
    std::string eventName;
    HxVal handler = hx_nul();
    bool once = false;
};

struct HxEventBus {
    std::mutex mtx;
    int64_t nextId = 1;
    std::vector<HxEventListener> listeners;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> schemas;
    std::deque<std::pair<std::string, HxVal>> history;
    static constexpr size_t MAX_HISTORY = 128;

    ~HxEventBus() {
        for (auto& l : listeners) hx_release_val(l.handler);
        for (auto& h : history) hx_release_val(h.second);
    }
};

static int event_bus_method(HxRuntimeAPI* rt, void* ptr, const char*, const char* method,
                            const HxVal* args, int64_t argc, HxVal* out) {
    auto* bus = static_cast<HxEventBus*>(ptr);
    std::string m = method ? method : "";

    if (m == "declarer") {
        std::string evName = hx_arg_str(args, argc, 0, "nom", "");
        if (evName.empty()) { hx_raise(rt, "ErreurValeur", "bus.declarer(nom, [schema]) attend un nom d'événement."); return 1; }
        std::unordered_map<std::string, std::string> fields;
        HxVal schVal = hx_nul();
        if (hx_arg_get(args, argc, 1, "schema", schVal)) {
            if (schVal.kind == HX_DICO && schVal.as.obj) {
                auto* d = static_cast<HxDict*>(schVal.as.obj);
                for (const auto& kv : d->entries) {
                    fields[hx_val_to_string(kv.first)] = hx_val_to_string(kv.second);
                }
            } else if (schVal.kind == HX_LISTE && schVal.as.obj) {
                auto* l = static_cast<HxList*>(schVal.as.obj);
                for (const auto& item : l->items) {
                    fields[hx_val_to_string(item)] = "tout";
                }
            }
            hx_release_val(schVal);
        }
        std::lock_guard<std::mutex> lk(bus->mtx);
        bus->schemas[evName] = std::move(fields);
        hx_assign_out(out, hx_bool(true));
        return 1;
    }

    if (m == "abonner" || m == "abonner_une_fois") {
        std::string evName = hx_arg_str(args, argc, 0, "nom", "");
        HxVal fnVal = hx_nul();
        if (evName.empty() || !hx_arg_get(args, argc, 1, "gestionnaire", fnVal) || fnVal.kind != HX_FONCTION) {
            hx_release_val(fnVal);
            hx_raise(rt, "ErreurType", "bus." + m + "(nom, fonction) attendu.");
            return 1;
        }
        int64_t subId = 0;
        {
            std::lock_guard<std::mutex> lk(bus->mtx);
            subId = bus->nextId++;
            bus->listeners.push_back({subId, evName, fnVal, m == "abonner_une_fois"});
        }
        hx_assign_out(out, hx_int(subId));
        return 1;
    }

    if (m == "desabonner") {
        int64_t subId = hx_arg_int(args, argc, 0, "id", -1);
        bool removed = false;
        {
            std::lock_guard<std::mutex> lk(bus->mtx);
            for (auto it = bus->listeners.begin(); it != bus->listeners.end(); ++it) {
                if (it->id == subId) {
                    hx_release_val(it->handler);
                    bus->listeners.erase(it);
                    removed = true;
                    break;
                }
            }
        }
        hx_assign_out(out, hx_bool(removed));
        return 1;
    }

    if (m == "emettre") {
        std::string evName = hx_arg_str(args, argc, 0, "nom", "");
        if (evName.empty()) { hx_raise(rt, "ErreurValeur", "bus.emettre(nom, [donnees]) attend un nom d'événement."); return 1; }
        HxVal payload = hx_nul();
        hx_arg_get(args, argc, 1, "donnees", payload);

        // Validate schema if event was declared with typed fields
        std::vector<HxVal> toCall;
        {
            std::lock_guard<std::mutex> lk(bus->mtx);
            auto sit = bus->schemas.find(evName);
            if (sit != bus->schemas.end() && !sit->second.empty()) {
                if (payload.kind != HX_DICO || !payload.as.obj) {
                    hx_release_val(payload);
                    hx_raise(rt, "ErreurType", "L'événement typé « " + evName + " » attend un dictionnaire de données conforme au schéma déclaré.");
                    return 1;
                }
                auto* pd = static_cast<HxDict*>(payload.as.obj);
                for (const auto& req : sit->second) {
                    HxVal k = hx_str_new(req.first), fv = hx_nul();
                    bool has = hx_dict_get(pd, k, fv);
                    hx_release_val(k);
                    if (!has) {
                        hx_release_val(fv);
                        hx_release_val(payload);
                        hx_raise(rt, "ErreurValeur", "Champ requis « " + req.first + " » manquant pour l'événement « " + evName + " ».");
                        return 1;
                    }
                    if (!matchesTypeName(fv, req.second)) {
                        std::string got = hx_type_name(fv);
                        hx_release_val(fv);
                        hx_release_val(payload);
                        hx_raise(rt, "ErreurType", "Champ « " + req.first + " » de l'événement « " + evName +
                                 " » : type attendu " + req.second + ", obtenu " + got + ".");
                        return 1;
                    }
                    hx_release_val(fv);
                }
            }

            // Record in bounded ring history
            HxVal hcopy = payload; hx_retain_val(hcopy);
            bus->history.emplace_back(evName, hcopy);
            if (bus->history.size() > HxEventBus::MAX_HISTORY) {
                hx_release_val(bus->history.front().second);
                bus->history.pop_front();
            }

            // Snapshot matching listeners (exact match or wildcard "*")
            std::vector<HxEventListener> kept;
            for (auto& l : bus->listeners) {
                if (l.eventName == evName || l.eventName == "*") {
                    HxVal h = l.handler; hx_retain_val(h);
                    toCall.push_back(h);
                    if (l.once) {
                        hx_release_val(l.handler);
                    } else {
                        kept.push_back(std::move(l));
                    }
                } else {
                    kept.push_back(std::move(l));
                }
            }
            bus->listeners = std::move(kept);
        }

        auto* errList = new HxList();
        int64_t called = 0;
        for (auto& fn : toCall) {
            HxVal ign = hx_nul();
            rt->call_val(rt, &fn, &payload, 1, &ign);
            hx_release_val(ign);
            ++called;
            if (rt->has_exception) {
                HxVal ev = hx_nul();
                rt->get_exc(rt, &ev);
                errList->items.push_back(hx_str_new(hx_val_to_string(ev)));
                hx_release_val(ev);
                rt->clear_exc(rt);
            }
            hx_release_val(fn);
        }
        hx_release_val(payload);

        auto* res = new HxDict();
        HxVal k1 = hx_str_new("emis"), v1 = hx_int(called);
        HxVal k2 = hx_str_new("erreurs"), v2 = hx_make_obj_val(errList);
        hx_dict_set(res, k1, v1); hx_dict_set(res, k2, v2);
        hx_release_val(k1); hx_release_val(k2); hx_release_val(v2);
        hx_assign_out(out, hx_make_obj_val(res));
        return 1;
    }

    if (m == "nombre_abonnes") {
        std::string evName = hx_arg_str(args, argc, 0, "nom", "");
        std::lock_guard<std::mutex> lk(bus->mtx);
        int64_t cnt = 0;
        for (const auto& l : bus->listeners) {
            if (evName.empty() || l.eventName == evName) ++cnt;
        }
        hx_assign_out(out, hx_int(cnt));
        return 1;
    }

    if (m == "historique") {
        std::string evName = hx_arg_str(args, argc, 0, "nom", "");
        std::lock_guard<std::mutex> lk(bus->mtx);
        auto* list = new HxList();
        for (const auto& h : bus->history) {
            if (!evName.empty() && h.first != evName) continue;
            auto* d = new HxDict();
            HxVal k1 = hx_str_new("nom"), v1 = hx_str_new(h.first);
            HxVal k2 = hx_str_new("donnees"), v2 = h.second; hx_retain_val(v2);
            hx_dict_set(d, k1, v1); hx_dict_set(d, k2, v2);
            hx_release_val(k1); hx_release_val(v1); hx_release_val(k2); hx_release_val(v2);
            list->items.push_back(hx_make_obj_val(d));
        }
        hx_assign_out(out, hx_make_obj_val(list));
        return 1;
    }

    if (m == "vider") {
        std::string evName = hx_arg_str(args, argc, 0, "nom", "");
        std::lock_guard<std::mutex> lk(bus->mtx);
        if (evName.empty()) {
            for (auto& l : bus->listeners) hx_release_val(l.handler);
            bus->listeners.clear();
        } else {
            std::vector<HxEventListener> kept;
            for (auto& l : bus->listeners) {
                if (l.eventName == evName) hx_release_val(l.handler);
                else kept.push_back(std::move(l));
            }
            bus->listeners = std::move(kept);
        }
        hx_assign_out(out, hx_nul());
        return 1;
    }

    return 0;
}

static HxVal make_event_bus_handle() {
    auto* bus = new HxEventBus();
    auto* h = new HxHandleObj(
        "BusEvenements", bus,
        [](void* p) { delete static_cast<HxEventBus*>(p); },
        event_bus_method, nullptr, nullptr);
    return hx_make_obj_val(h);
}

// ============================================================================
// 2. Full TOML Parser & Serializer (used by `configuration` and `serialisation`)
// ============================================================================

static std::string stripTomlComment(const std::string& line) {
    bool inDbl = false, inSgl = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && inDbl && i + 1 < line.size()) { ++i; continue; }
        if (c == '"' && !inSgl) inDbl = !inDbl;
        else if (c == '\'' && !inDbl) inSgl = !inSgl;
        else if (c == '#' && !inDbl && !inSgl) return line.substr(0, i);
    }
    return line;
}

static HxVal parseTomlValue(HxRuntimeAPI* rt, const std::string& raw, int lineNo);

static std::vector<std::string> splitTopLevelCommas(const std::string& s) {
    std::vector<std::string> parts;
    std::string cur;
    int depthSq = 0, depthCurly = 0;
    bool inDbl = false, inSgl = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\\' && inDbl && i + 1 < s.size()) { cur.push_back(c); cur.push_back(s[++i]); continue; }
        if (c == '"' && !inSgl) inDbl = !inDbl;
        else if (c == '\'' && !inDbl) inSgl = !inSgl;
        else if (!inDbl && !inSgl) {
            if (c == '[') ++depthSq;
            else if (c == ']') --depthSq;
            else if (c == '{') ++depthCurly;
            else if (c == '}') --depthCurly;
            else if (c == ',' && depthSq == 0 && depthCurly == 0) {
                std::string t = trim(cur);
                if (!t.empty()) parts.push_back(t);
                cur.clear();
                continue;
            }
        }
        cur.push_back(c);
    }
    std::string t = trim(cur);
    if (!t.empty()) parts.push_back(t);
    return parts;
}

static HxVal parseTomlValue(HxRuntimeAPI* rt, const std::string& raw, int lineNo) {
    std::string v = trim(raw);
    if (v.empty()) {
        hx_raise(rt, "ErreurConfiguration", "Valeur TOML manquante à la ligne " + std::to_string(lineNo) + ".");
        return hx_nul();
    }
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
        std::string res;
        for (size_t i = 1; i + 1 < v.size(); ++i) {
            if (v[i] == '\\' && i + 2 < v.size()) {
                ++i;
                switch (v[i]) {
                    case 'n': res.push_back('\n'); break;
                    case 'r': res.push_back('\r'); break;
                    case 't': res.push_back('\t'); break;
                    case '"': res.push_back('"'); break;
                    case '\\': res.push_back('\\'); break;
                    default: res.push_back(v[i]); break;
                }
            } else res.push_back(v[i]);
        }
        return hx_str_new(res);
    }
    if (v.size() >= 2 && v.front() == '\'' && v.back() == '\'') {
        return hx_str_new(v.substr(1, v.size() - 2));
    }
    if (v == "true" || v == "vrai") return hx_bool(true);
    if (v == "false" || v == "faux") return hx_bool(false);
    if (v.front() == '[' && v.back() == ']') {
        auto* list = new HxList();
        auto items = splitTopLevelCommas(v.substr(1, v.size() - 2));
        for (const auto& it : items) {
            HxVal elem = parseTomlValue(rt, it, lineNo);
            if (rt->has_exception) { hx_release_val(elem); delete list; return hx_nul(); }
            list->items.push_back(elem);
        }
        return hx_make_obj_val(list);
    }
    if (v.front() == '{' && v.back() == '}') {
        auto* dic = new HxDict();
        auto items = splitTopLevelCommas(v.substr(1, v.size() - 2));
        for (const auto& it : items) {
            size_t eq = it.find('=');
            if (eq == std::string::npos) {
                delete dic;
                hx_raise(rt, "ErreurConfiguration", "Table TOML en ligne invalide à la ligne " + std::to_string(lineNo) + " : '=' attendu.");
                return hx_nul();
            }
            std::string k = trim(it.substr(0, eq));
            if (k.size() >= 2 && ((k.front() == '"' && k.back() == '"') || (k.front() == '\'' && k.back() == '\''))) {
                k = k.substr(1, k.size() - 2);
            }
            HxVal val = parseTomlValue(rt, it.substr(eq + 1), lineNo);
            if (rt->has_exception) { hx_release_val(val); delete dic; return hx_nul(); }
            HxVal kv = hx_str_new(k);
            hx_dict_set(dic, kv, val);
            hx_release_val(kv); hx_release_val(val);
        }
        return hx_make_obj_val(dic);
    }
    // Strip underscores in numeric literals (e.g. 1_000)
    std::string numClean;
    for (char c : v) if (c != '_') numClean.push_back(c);
    try {
        size_t pos = 0;
        if (numClean.find('.') != std::string::npos || numClean.find('e') != std::string::npos || numClean.find('E') != std::string::npos) {
            double d = std::stod(numClean, &pos);
            if (pos == numClean.size()) return hx_float(d);
        } else {
            int64_t iv = std::stoll(numClean, &pos, 0);
            if (pos == numClean.size()) return hx_int(iv);
        }
    } catch (...) {}

    hx_raise(rt, "ErreurConfiguration", "Valeur TOML invalide à la ligne " + std::to_string(lineNo) + " : « " + v + " ».");
    return hx_nul();
}

static HxDict* ensureNestedDict(HxDict* root, const std::vector<std::string>& path) {
    HxDict* cur = root;
    for (const auto& seg : path) {
        HxVal k = hx_str_new(seg);
        HxVal existing = hx_nul();
        if (hx_dict_get(cur, k, existing)) {
            if (existing.kind == HX_DICO && existing.as.obj) {
                cur = static_cast<HxDict*>(existing.as.obj);
                hx_release_val(existing);
                hx_release_val(k);
                continue;
            }
            hx_release_val(existing);
        }
        auto* child = new HxDict();
        HxVal cv = hx_make_obj_val(child);
        hx_dict_set(cur, k, cv);
        hx_release_val(cv);
        hx_release_val(k);
        cur = child;
    }
    return cur;
}

static HxVal parseTomlDocument(HxRuntimeAPI* rt, const std::string& text) {
    auto* root = new HxDict();
    HxDict* currentSection = root;
    std::istringstream iss(text);
    std::string rawLine;
    int lineNo = 0;
    while (std::getline(iss, rawLine)) {
        ++lineNo;
        std::string line = trim(stripTomlComment(rawLine));
        if (line.empty()) continue;

        if (line.front() == '[' && line.back() == ']') {
            std::string secName = trim(line.substr(1, line.size() - 2));
            if (secName.empty()) {
                delete root;
                hx_raise(rt, "ErreurConfiguration", "Nom de section TOML vide à la ligne " + std::to_string(lineNo) + ".");
                return hx_nul();
            }
            std::vector<std::string> segs;
            std::istringstream sss(secName);
            std::string seg;
            while (std::getline(sss, seg, '.')) {
                seg = trim(seg);
                if (!seg.empty()) segs.push_back(seg);
            }
            currentSection = ensureNestedDict(root, segs);
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            delete root;
            hx_raise(rt, "ErreurConfiguration", "Syntaxe TOML invalide à la ligne " + std::to_string(lineNo) + " : '=' attendu dans « " + line + " ».");
            return hx_nul();
        }
        std::string key = trim(line.substr(0, eq));
        std::string valStr = trim(line.substr(eq + 1));
        if (key.size() >= 2 && ((key.front() == '"' && key.back() == '"') || (key.front() == '\'' && key.back() == '\''))) {
            key = key.substr(1, key.size() - 2);
        }
        HxVal val = parseTomlValue(rt, valStr, lineNo);
        if (rt->has_exception) {
            hx_release_val(val);
            delete root;
            return hx_nul();
        }
        // Dotted key support: `a.b = 1`
        if (key.find('.') != std::string::npos) {
            std::vector<std::string> segs;
            std::istringstream kss(key);
            std::string seg;
            while (std::getline(kss, seg, '.')) segs.push_back(trim(seg));
            std::string leaf = segs.back();
            segs.pop_back();
            HxDict* target = ensureNestedDict(currentSection, segs);
            HxVal kv = hx_str_new(leaf);
            hx_dict_set(target, kv, val);
            hx_release_val(kv);
        } else {
            HxVal kv = hx_str_new(key);
            hx_dict_set(currentSection, kv, val);
            hx_release_val(kv);
        }
        hx_release_val(val);
    }
    return hx_make_obj_val(root);
}

static std::string tomlEscapeStr(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    return out + "\"";
}

static std::string tomlSerializeVal(const HxVal& v) {
    switch (v.kind) {
        case HX_BOOL: return v.as.i ? "true" : "false";
        case HX_ENTIER: return std::to_string(v.as.i);
        case HX_DECIMAL: {
            std::ostringstream o; o << std::setprecision(15) << v.as.f;
            std::string s = o.str();
            if (s.find('.') == std::string::npos && s.find('e') == std::string::npos) s += ".0";
            return s;
        }
        case HX_TEXTE: return tomlEscapeStr(static_cast<HxString*>(v.as.obj)->data);
        case HX_LISTE: {
            auto* l = static_cast<HxList*>(v.as.obj);
            std::string r = "[";
            for (size_t i = 0; i < l->items.size(); ++i) {
                if (i) r += ", ";
                r += tomlSerializeVal(l->items[i]);
            }
            return r + "]";
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(v.as.obj);
            std::string r = "{ ";
            for (size_t i = 0; i < d->entries.size(); ++i) {
                if (i) r += ", ";
                r += hx_val_to_string(d->entries[i].first) + " = " + tomlSerializeVal(d->entries[i].second);
            }
            return r + " }";
        }
        default: return tomlEscapeStr(hx_val_to_string(v));
    }
}

static void tomlSerializeDict(const HxDict* d, const std::string& prefix, std::ostringstream& out) {
    // Scalars & arrays first
    for (const auto& kv : d->entries) {
        if (kv.second.kind == HX_DICO) continue;
        out << hx_val_to_string(kv.first) << " = " << tomlSerializeVal(kv.second) << "\n";
    }
    // Nested sections after
    for (const auto& kv : d->entries) {
        if (kv.second.kind != HX_DICO || !kv.second.as.obj) continue;
        std::string k = hx_val_to_string(kv.first);
        std::string full = prefix.empty() ? k : (prefix + "." + k);
        out << "\n[" << full << "]\n";
        tomlSerializeDict(static_cast<HxDict*>(kv.second.as.obj), full, out);
    }
}

static void mergeDictDeep(HxDict* dst, const HxDict* src) {
    for (const auto& kv : src->entries) {
        if (kv.second.kind == HX_DICO && kv.second.as.obj) {
            HxVal cur = hx_nul();
            if (hx_dict_get(dst, kv.first, cur)) {
                if (cur.kind == HX_DICO && cur.as.obj) {
                    mergeDictDeep(static_cast<HxDict*>(cur.as.obj), static_cast<HxDict*>(kv.second.as.obj));
                    hx_release_val(cur);
                    continue;
                }
                hx_release_val(cur);
            }
            auto* cpy = new HxDict();
            mergeDictDeep(cpy, static_cast<HxDict*>(kv.second.as.obj));
            HxVal cv = hx_make_obj_val(cpy);
            hx_dict_set(dst, kv.first, cv);
            hx_release_val(cv);
        } else {
            hx_dict_set(dst, kv.first, kv.second);
        }
    }
}

static HxVal validateAgainstSchema(const HxVal& dataVal, const HxVal& schemaVal) {
    auto* errs = new HxList();
    auto* outData = new HxDict();
    if (dataVal.kind == HX_DICO && dataVal.as.obj) {
        mergeDictDeep(outData, static_cast<HxDict*>(dataVal.as.obj));
    }

    if (schemaVal.kind == HX_DICO && schemaVal.as.obj) {
        auto* sd = static_cast<HxDict*>(schemaVal.as.obj);
        for (const auto& kv : sd->entries) {
            std::string field = hx_val_to_string(kv.first);
            HxVal fk = hx_str_new(field);
            HxVal fval = hx_nul();
            bool hasVal = hx_dict_get(outData, fk, fval);

            std::string expectedType;
            bool required = false;
            bool hasDefault = false;
            HxVal defVal = hx_nul();
            bool hasMin = false, hasMax = false;
            double minV = 0.0, maxV = 0.0;
            HxVal allowedVals = hx_nul();

            if (kv.second.kind == HX_TEXTE) {
                expectedType = hx_val_to_string(kv.second);
                required = true;
            } else if (kv.second.kind == HX_DICO && kv.second.as.obj) {
                auto* rule = static_cast<HxDict*>(kv.second.as.obj);
                HxVal tmp = hx_nul();
                auto getRule = [&](const char* rk, HxVal& outR) {
                    HxVal k = hx_str_new(rk);
                    bool ok = hx_dict_get(rule, k, outR);
                    hx_release_val(k);
                    return ok;
                };
                if (getRule("type", tmp)) { expectedType = hx_val_to_string(tmp); hx_release_val(tmp); }
                if (getRule("requis", tmp)) { required = hx_val_is_truthy(tmp); hx_release_val(tmp); }
                if (getRule("defaut", defVal)) { hasDefault = true; }
                if (getRule("min", tmp)) { hasMin = hx_val_as_number(tmp, minV); hx_release_val(tmp); }
                if (getRule("max", tmp)) { hasMax = hx_val_as_number(tmp, maxV); hx_release_val(tmp); }
                getRule("valeurs", allowedVals);
            }

            if (!hasVal) {
                if (hasDefault) {
                    hx_dict_set(outData, fk, defVal);
                    fval = defVal;
                    hx_retain_val(fval);
                    hasVal = true;
                } else if (required) {
                    errs->items.push_back(hx_str_new("Clé de configuration requise manquante : « " + field + " »."));
                }
            }

            if (hasVal) {
                if (!expectedType.empty() && !matchesTypeName(fval, expectedType)) {
                    errs->items.push_back(hx_str_new(
                        "Type invalide pour « " + field + " » : attendu « " + expectedType +
                        " », obtenu « " + hx_type_name(fval) + " »."));
                } else {
                    double numVal = 0.0;
                    if ((hasMin || hasMax) && hx_val_as_number(fval, numVal)) {
                        if (hasMin && numVal < minV) {
                            errs->items.push_back(hx_str_new(
                                "Valeur trop petite pour « " + field + " » : " + hx_val_to_string(fval) +
                                " < minimum autorisé (" + std::to_string(minV) + ")."));
                        }
                        if (hasMax && numVal > maxV) {
                            errs->items.push_back(hx_str_new(
                                "Valeur trop grande pour « " + field + " » : " + hx_val_to_string(fval) +
                                " > maximum autorisé (" + std::to_string(maxV) + ")."));
                        }
                    }
                    if (allowedVals.kind == HX_LISTE && allowedVals.as.obj) {
                        auto* al = static_cast<HxList*>(allowedVals.as.obj);
                        bool ok = false;
                        for (const auto& a : al->items) if (hx_val_equals(a, fval)) { ok = true; break; }
                        if (!ok) {
                            errs->items.push_back(hx_str_new(
                                "Valeur non autorisée pour « " + field + " » : « " + hx_val_to_string(fval) + " »."));
                        }
                    }
                }
            }
            hx_release_val(fval);
            hx_release_val(defVal);
            hx_release_val(allowedVals);
            hx_release_val(fk);
        }
    }

    bool valid = errs->items.empty();
    auto* res = new HxDict();
    HxVal k1 = hx_str_new("valide"), v1 = hx_bool(valid);
    HxVal k2 = hx_str_new("donnees"), v2 = hx_make_obj_val(outData);
    HxVal k3 = hx_str_new("erreurs"), v3 = hx_make_obj_val(errs);
    hx_dict_set(res, k1, v1); hx_dict_set(res, k2, v2); hx_dict_set(res, k3, v3);
    hx_release_val(k1); hx_release_val(k2); hx_release_val(v2); hx_release_val(k3); hx_release_val(v3);
    return hx_make_obj_val(res);
}

// ============================================================================
// 3. Versioned Binary Format `HXB1` with CRC32 (`serialisation`)
// ============================================================================

enum HxbTag : uint8_t {
    HXB_NUL    = 0x00,
    HXB_BOOL   = 0x01,
    HXB_INT    = 0x02,
    HXB_FLOAT  = 0x03,
    HXB_STR    = 0x04,
    HXB_LIST   = 0x05,
    HXB_DICT   = 0x06,
    HXB_TUPLE  = 0x07,
    HXB_SET    = 0x08,
    HXB_ENUM   = 0x09
};

static void writeU16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}
static void writeU32(std::vector<uint8_t>& buf, uint32_t v) {
    for (int i = 0; i < 4; ++i) buf.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}
static void writeU64(std::vector<uint8_t>& buf, uint64_t v) {
    for (int i = 0; i < 8; ++i) buf.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}

static bool hxbEncodeValue(const HxVal& v, std::vector<uint8_t>& buf, std::string& err, int depth = 0) {
    if (depth > 64) { err = "Profondeur de sérialisation binaire maximale (64) dépassée."; return false; }
    switch (v.kind) {
        case HX_NUL: buf.push_back(HXB_NUL); return true;
        case HX_BOOL: buf.push_back(HXB_BOOL); buf.push_back(v.as.i ? 1 : 0); return true;
        case HX_ENTIER: buf.push_back(HXB_INT); writeU64(buf, static_cast<uint64_t>(v.as.i)); return true;
        case HX_DECIMAL: {
            buf.push_back(HXB_FLOAT);
            uint64_t bits = 0;
            std::memcpy(&bits, &v.as.f, 8);
            writeU64(buf, bits);
            return true;
        }
        case HX_TEXTE: {
            const auto& s = static_cast<HxString*>(v.as.obj)->data;
            buf.push_back(HXB_STR);
            writeU32(buf, static_cast<uint32_t>(s.size()));
            buf.insert(buf.end(), s.begin(), s.end());
            return true;
        }
        case HX_LISTE: {
            auto* l = static_cast<HxList*>(v.as.obj);
            buf.push_back(HXB_LIST);
            writeU32(buf, static_cast<uint32_t>(l->items.size()));
            for (const auto& x : l->items) if (!hxbEncodeValue(x, buf, err, depth + 1)) return false;
            return true;
        }
        case HX_TUPLE: {
            auto* t = static_cast<HxTuple*>(v.as.obj);
            buf.push_back(HXB_TUPLE);
            writeU32(buf, static_cast<uint32_t>(t->items.size()));
            for (const auto& x : t->items) if (!hxbEncodeValue(x, buf, err, depth + 1)) return false;
            return true;
        }
        case HX_ENSEMBLE: {
            auto* s = static_cast<HxSet*>(v.as.obj);
            buf.push_back(HXB_SET);
            writeU32(buf, static_cast<uint32_t>(s->items.size()));
            for (const auto& x : s->items) if (!hxbEncodeValue(x, buf, err, depth + 1)) return false;
            return true;
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(v.as.obj);
            buf.push_back(HXB_DICT);
            writeU32(buf, static_cast<uint32_t>(d->entries.size()));
            for (const auto& kv : d->entries) {
                if (!hxbEncodeValue(kv.first, buf, err, depth + 1)) return false;
                if (!hxbEncodeValue(kv.second, buf, err, depth + 1)) return false;
            }
            return true;
        }
        case HX_OBJET: {
            auto* o = static_cast<HxObject*>(v.as.obj);
            buf.push_back(HXB_DICT);
            writeU32(buf, static_cast<uint32_t>(o->fields.size()));
            for (const auto& kv : o->fields) {
                HxVal ks = hx_str_new(kv.first);
                bool ok = hxbEncodeValue(ks, buf, err, depth + 1) && hxbEncodeValue(kv.second, buf, err, depth + 1);
                hx_release_val(ks);
                if (!ok) return false;
            }
            return true;
        }
        case HX_ENUM: {
            auto* e = static_cast<HxEnumVal*>(v.as.obj);
            buf.push_back(HXB_ENUM);
            writeU32(buf, static_cast<uint32_t>(e->enum_name.size()));
            buf.insert(buf.end(), e->enum_name.begin(), e->enum_name.end());
            writeU32(buf, static_cast<uint32_t>(e->variant_name.size()));
            buf.insert(buf.end(), e->variant_name.begin(), e->variant_name.end());
            writeU32(buf, static_cast<uint32_t>(e->payload.size()));
            for (const auto& p : e->payload) if (!hxbEncodeValue(p, buf, err, depth + 1)) return false;
            return true;
        }
        default:
            err = "Le type « " + hx_type_name(v) + " » ne peut pas être sérialisé en binaire HXB1.";
            return false;
    }
}

struct HxbReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    std::string err;

    bool readBytes(void* dst, size_t n) {
        if (pos + n > size) { err = "Flux binaire HXB1 tronqué."; return false; }
        std::memcpy(dst, data + pos, n);
        pos += n;
        return true;
    }
    bool readU16(uint16_t& v) {
        uint8_t b[2]; if (!readBytes(b, 2)) return false;
        v = static_cast<uint16_t>(b[0] | (uint16_t(b[1]) << 8));
        return true;
    }
    bool readU32(uint32_t& v) {
        uint8_t b[4]; if (!readBytes(b, 4)) return false;
        v = uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
        return true;
    }
    bool readU64(uint64_t& v) {
        uint8_t b[8]; if (!readBytes(b, 8)) return false;
        v = 0;
        for (int i = 0; i < 8; ++i) v |= (uint64_t(b[i]) << (i * 8));
        return true;
    }
    bool readStr(std::string& s) {
        uint32_t len = 0;
        if (!readU32(len) || pos + len > size) { err = "Chaîne HXB1 invalide ou tronquée."; return false; }
        s.assign(reinterpret_cast<const char*>(data + pos), len);
        pos += len;
        return true;
    }
    bool decodeValue(HxVal& out, int depth = 0) {
        if (depth > 64) { err = "Profondeur de décodage HXB1 excessive."; return false; }
        uint8_t tag = 0;
        if (!readBytes(&tag, 1)) return false;
        switch (tag) {
            case HXB_NUL: out = hx_nul(); return true;
            case HXB_BOOL: {
                uint8_t b = 0; if (!readBytes(&b, 1)) return false;
                out = hx_bool(b != 0); return true;
            }
            case HXB_INT: {
                uint64_t u = 0; if (!readU64(u)) return false;
                out = hx_int(static_cast<int64_t>(u)); return true;
            }
            case HXB_FLOAT: {
                uint64_t u = 0; if (!readU64(u)) return false;
                double d = 0.0; std::memcpy(&d, &u, 8);
                out = hx_float(d); return true;
            }
            case HXB_STR: {
                std::string s; if (!readStr(s)) return false;
                out = hx_str_new(s); return true;
            }
            case HXB_LIST: {
                uint32_t n = 0; if (!readU32(n)) return false;
                auto* l = new HxList();
                for (uint32_t i = 0; i < n; ++i) {
                    HxVal it = hx_nul();
                    if (!decodeValue(it, depth + 1)) { delete l; return false; }
                    l->items.push_back(it);
                }
                out = hx_make_obj_val(l); return true;
            }
            case HXB_TUPLE: {
                uint32_t n = 0; if (!readU32(n)) return false;
                auto* t = new HxTuple();
                for (uint32_t i = 0; i < n; ++i) {
                    HxVal it = hx_nul();
                    if (!decodeValue(it, depth + 1)) { delete t; return false; }
                    t->items.push_back(it);
                }
                out = hx_make_obj_val(t); return true;
            }
            case HXB_SET: {
                uint32_t n = 0; if (!readU32(n)) return false;
                auto* s = new HxSet();
                for (uint32_t i = 0; i < n; ++i) {
                    HxVal it = hx_nul();
                    if (!decodeValue(it, depth + 1)) { delete s; return false; }
                    hx_set_add(s, it);
                    hx_release_val(it);
                }
                out = hx_make_obj_val(s); return true;
            }
            case HXB_DICT: {
                uint32_t n = 0; if (!readU32(n)) return false;
                auto* d = new HxDict();
                for (uint32_t i = 0; i < n; ++i) {
                    HxVal k = hx_nul(), v = hx_nul();
                    if (!decodeValue(k, depth + 1) || !decodeValue(v, depth + 1)) {
                        hx_release_val(k); hx_release_val(v); delete d; return false;
                    }
                    hx_dict_set(d, k, v);
                    hx_release_val(k); hx_release_val(v);
                }
                out = hx_make_obj_val(d); return true;
            }
            case HXB_ENUM: {
                std::string en, vn; uint32_t n = 0;
                if (!readStr(en) || !readStr(vn) || !readU32(n)) return false;
                auto* ev = new HxEnumVal(en, vn);
                for (uint32_t i = 0; i < n; ++i) {
                    HxVal p = hx_nul();
                    if (!decodeValue(p, depth + 1)) { delete ev; return false; }
                    ev->payload.push_back(p);
                }
                out = hx_make_obj_val(ev); return true;
            }
            default:
                err = "Balise de type HXB1 inconnue : " + std::to_string(tag);
                return false;
        }
    }
};

static std::string toHexStr(const std::vector<uint8_t>& data) {
    static const char hx[] = "0123456789abcdef";
    std::string out; out.reserve(data.size() * 2);
    for (uint8_t b : data) { out.push_back(hx[b >> 4]); out.push_back(hx[b & 0x0F]); }
    return out;
}

static bool fromHexStr(const std::string& hex, std::vector<uint8_t>& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear(); out.reserve(hex.size() / 2);
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nib(hex[i]), lo = nib(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

} // namespace

// ============================================================================
// Public Module Builders
// ============================================================================

HxVal hx_build_mod_evenements(HxRuntimeAPI*) {
    auto* m = new HxObject("evenements", true);
    auto sharedBus = std::make_shared<HxEventBus>();
    auto makeSharedHandle = [](std::shared_ptr<HxEventBus> sp) -> HxVal {
        auto* holder = new std::shared_ptr<HxEventBus>(std::move(sp));
        auto* h = new HxHandleObj(
            "BusEvenements", holder,
            [](void* p) { delete static_cast<std::shared_ptr<HxEventBus>*>(p); },
            [](HxRuntimeAPI* rt, void* p, const char* tag, const char* meth,
               const HxVal* args, int64_t argc, HxVal* out) -> int {
                auto* sp = static_cast<std::shared_ptr<HxEventBus>*>(p);
                return (sp && *sp) ? event_bus_method(rt, sp->get(), tag, meth, args, argc, out) : 0;
            },
            nullptr, nullptr);
        return hx_make_obj_val(h);
    };
    add_fn(m, "creer_bus", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        hx_assign_out(out, make_event_bus_handle());
    });
    add_fn(m, "bus_global", [sharedBus, makeSharedHandle](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        hx_assign_out(out, makeSharedHandle(sharedBus));
    });
    return hx_make_obj_val(m);
}

HxVal hx_build_mod_configuration(HxRuntimeAPI*) {
    auto* m = new HxObject("configuration", true);
    add_fn(m, "analyser_toml", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string txt = hx_arg_str(a, n, 0, "texte", "");
        HxVal res = parseTomlDocument(rt, txt);
        if (!rt->has_exception) hx_assign_out(out, res);
        else hx_release_val(res);
    });
    add_fn(m, "serialiser_toml", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_DICO || !a[0].as.obj) {
            hx_raise(rt, "ErreurType", "configuration.serialiser_toml() attend un dictionnaire.");
            return;
        }
        std::ostringstream o;
        tomlSerializeDict(static_cast<HxDict*>(a[0].as.obj), "", o);
        hx_assign_out(out, hx_str_new(o.str()));
    });
    add_fn(m, "valider", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "configuration.valider(donnees, schema) attend 2 arguments."); return; }
        hx_assign_out(out, validateAgainstSchema(a[0], a[1]));
    });
    add_fn(m, "charger", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string chemin = hx_arg_str(a, n, 0, "chemin", "");
        if (chemin.empty()) { hx_raise(rt, "ErreurConfiguration", "configuration.charger(chemin, [options]) attend un chemin de fichier."); return; }
        std::ifstream f(fs::u8path(chemin), std::ios::binary);
        if (!f) { hx_raise(rt, "ErreurConfiguration", "Fichier de configuration introuvable : « " + chemin + " »."); return; }
        std::ostringstream ss; ss << f.rdbuf();
        std::string content = ss.str();

        // Detect JSON vs TOML by extension or first non-ws char
        std::string trimmed = trim(content);
        bool isJson = (fs::u8path(chemin).extension() == ".json") || (!trimmed.empty() && trimmed.front() == '{');
        HxVal parsed = isJson ? hx_json_parse_string(rt, content) : parseTomlDocument(rt, content);
        if (rt->has_exception) { hx_release_val(parsed); return; }
        if (parsed.kind != HX_DICO || !parsed.as.obj) {
            hx_release_val(parsed);
            hx_raise(rt, "ErreurConfiguration", "La racine du fichier de configuration doit être un dictionnaire/objet.");
            return;
        }
        auto* cfg = static_cast<HxDict*>(parsed.as.obj);

        // Read options: profil, prefixe_env, schema, strict
        std::string profil = hx_arg_str(a, n, -1, "profil", "");
        if (profil.empty()) {
            if (const char* envP = std::getenv("HEXAL_ENV"); envP && *envP) profil = envP;
        }
        std::string envPrefix = hx_arg_str(a, n, -1, "prefixe_env", "");
        bool strict = hx_arg_bool(a, n, -1, "strict", true);
        HxVal schemaVal = hx_nul();
        bool hasSchema = hx_arg_get(a, n, 1, "schema", schemaVal);
        if (hasSchema && schemaVal.kind == HX_DICO && schemaVal.as.obj) {
            // Check if positional arg 1 is an options dict containing profil/schema/prefixe_env
            auto* optD = static_cast<HxDict*>(schemaVal.as.obj);
            HxVal tmp = hx_nul();
            auto getOpt = [&](const char* k, HxVal& v) {
                HxVal ks = hx_str_new(k); bool ok = hx_dict_get(optD, ks, v); hx_release_val(ks); return ok;
            };
            bool looksLikeOpts = false;
            if (getOpt("profil", tmp)) { profil = hx_val_to_string(tmp); hx_release_val(tmp); looksLikeOpts = true; }
            if (getOpt("prefixe_env", tmp)) { envPrefix = hx_val_to_string(tmp); hx_release_val(tmp); looksLikeOpts = true; }
            if (getOpt("strict", tmp)) { strict = hx_val_is_truthy(tmp); hx_release_val(tmp); looksLikeOpts = true; }
            if (getOpt("schema", tmp)) {
                hx_release_val(schemaVal);
                schemaVal = tmp;
                looksLikeOpts = true;
            } else if (looksLikeOpts) {
                hx_release_val(schemaVal);
                hasSchema = false;
            }
        }

        // Apply profile overlay from [profils.<profil>] if present
        if (!profil.empty()) {
            HxVal kp = hx_str_new("profils"), pv = hx_nul();
            if (hx_dict_get(cfg, kp, pv) && pv.kind == HX_DICO && pv.as.obj) {
                HxVal kn = hx_str_new(profil), profDict = hx_nul();
                if (hx_dict_get(static_cast<HxDict*>(pv.as.obj), kn, profDict) && profDict.kind == HX_DICO && profDict.as.obj) {
                    mergeDictDeep(cfg, static_cast<HxDict*>(profDict.as.obj));
                }
                hx_release_val(kn); hx_release_val(profDict);
            }
            hx_release_val(kp); hx_release_val(pv);
        }

        // Apply environment variable overrides matching PREFIX_<KEY> for keys in cfg or schema
        if (!envPrefix.empty()) {
            std::vector<std::string> candidateKeys;
            for (const auto& kv : cfg->entries) candidateKeys.push_back(hx_val_to_string(kv.first));
            if (hasSchema && schemaVal.kind == HX_DICO && schemaVal.as.obj) {
                for (const auto& kv : static_cast<HxDict*>(schemaVal.as.obj)->entries)
                    candidateKeys.push_back(hx_val_to_string(kv.first));
            }
            for (const auto& k : candidateKeys) {
                std::string envName = envPrefix + toUpperAscii(k);
                if (const char* ev = std::getenv(envName.c_str())) {
                    std::string sv(ev);
                    HxVal converted = hx_str_new(sv);
                    if (sv == "true" || sv == "vrai") { hx_release_val(converted); converted = hx_bool(true); }
                    else if (sv == "false" || sv == "faux") { hx_release_val(converted); converted = hx_bool(false); }
                    else {
                        try {
                            size_t p = 0;
                            if (sv.find('.') != std::string::npos) {
                                double dv = std::stod(sv, &p);
                                if (p == sv.size()) { hx_release_val(converted); converted = hx_float(dv); }
                            } else if (!sv.empty()) {
                                int64_t iv = std::stoll(sv, &p, 10);
                                if (p == sv.size()) { hx_release_val(converted); converted = hx_int(iv); }
                            }
                        } catch (...) {}
                    }
                    HxVal fk = hx_str_new(k);
                    hx_dict_set(cfg, fk, converted);
                    hx_release_val(fk); hx_release_val(converted);
                }
            }
        }

        if (hasSchema && schemaVal.kind == HX_DICO) {
            HxVal vres = validateAgainstSchema(parsed, schemaVal);
            hx_release_val(schemaVal);
            hx_release_val(parsed);
            auto* vd = static_cast<HxDict*>(vres.as.obj);
            HxVal kv = hx_str_new("valide"), vv = hx_nul();
            hx_dict_get(vd, kv, vv); hx_release_val(kv);
            bool ok = hx_val_is_truthy(vv); hx_release_val(vv);
            if (!ok && strict) {
                HxVal ke = hx_str_new("erreurs"), ev = hx_nul();
                hx_dict_get(vd, ke, ev); hx_release_val(ke);
                std::string msg = "Configuration invalide dans « " + chemin + " » : ";
                if (ev.kind == HX_LISTE && ev.as.obj) {
                    auto* l = static_cast<HxList*>(ev.as.obj);
                    for (size_t i = 0; i < l->items.size(); ++i) {
                        if (i) msg += " | ";
                        msg += hx_val_to_string(l->items[i]);
                    }
                }
                hx_release_val(ev); hx_release_val(vres);
                hx_raise(rt, "ErreurConfiguration", msg);
                return;
            }
            HxVal kd = hx_str_new("donnees"), dv = hx_nul();
            hx_dict_get(vd, kd, dv); hx_release_val(kd); hx_release_val(vres);
            hx_assign_out(out, dv);
            return;
        }
        hx_release_val(schemaVal);
        hx_assign_out(out, parsed);
    });
    return hx_make_obj_val(m);
}

HxVal hx_build_mod_serialisation(HxRuntimeAPI*) {
    auto* m = new HxObject("serialisation", true);
    add_fn(m, "vers_json", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "serialisation.vers_json(valeur, [joli]) attendu."); return; }
        bool pretty = hx_arg_bool(a, n, 1, "joli", false);
        hx_assign_out(out, hx_str_new(hx_json_stringify(a[0], pretty)));
    });
    add_fn(m, "depuis_json", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string txt = hx_arg_str(a, n, 0, "texte", "");
        HxVal v = hx_json_parse_string(rt, txt);
        if (!rt->has_exception) hx_assign_out(out, v);
        else hx_release_val(v);
    });
    add_fn(m, "vers_toml", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_DICO || !a[0].as.obj) {
            hx_raise(rt, "ErreurType", "serialisation.vers_toml() attend un dictionnaire."); return;
        }
        std::ostringstream o;
        tomlSerializeDict(static_cast<HxDict*>(a[0].as.obj), "", o);
        hx_assign_out(out, hx_str_new(o.str()));
    });
    add_fn(m, "depuis_toml", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string txt = hx_arg_str(a, n, 0, "texte", "");
        HxVal v = parseTomlDocument(rt, txt);
        if (!rt->has_exception) hx_assign_out(out, v);
        else hx_release_val(v);
    });
    add_fn(m, "encoder_binaire", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "serialisation.encoder_binaire(valeur, [version]) attendu."); return; }
        int64_t ver = hx_arg_int(a, n, 1, "version", 1);
        if (ver < 1 || ver > 65535) { hx_raise(rt, "ErreurSerialisation", "Version binaire HXB1 invalide (1..65535)."); return; }
        std::vector<uint8_t> buf = {'H', 'X', 'B', '1'};
        writeU16(buf, static_cast<uint16_t>(ver));
        std::string err;
        if (!hxbEncodeValue(a[0], buf, err)) {
            hx_raise(rt, "ErreurSerialisation", err);
            return;
        }
        uint32_t crc = hx_crc32_bytes(buf.data(), buf.size());
        writeU32(buf, crc);
        hx_assign_out(out, hx_str_new(toHexStr(buf)));
    });
    add_fn(m, "decoder_binaire", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string hex = hx_arg_str(a, n, 0, "donnees", "");
        int64_t minVer = hx_arg_int(a, n, 1, "version_min", 1);
        int64_t maxVer = hx_arg_int(a, n, 2, "version_max", 65535);
        std::vector<uint8_t> bytes;
        if (!fromHexStr(hex, bytes) || bytes.size() < 10) {
            hx_raise(rt, "ErreurSerialisation", "Flux binaire HXB1 invalide ou corrompu (hexadécimal attendu).");
            return;
        }
        if (bytes[0] != 'H' || bytes[1] != 'X' || bytes[2] != 'B' || bytes[3] != '1') {
            hx_raise(rt, "ErreurSerialisation", "En-tête binaire HXB1 introuvable.");
            return;
        }
        size_t payloadEnd = bytes.size() - 4;
        uint32_t expectedCrc = uint32_t(bytes[payloadEnd]) | (uint32_t(bytes[payloadEnd + 1]) << 8) |
                               (uint32_t(bytes[payloadEnd + 2]) << 16) | (uint32_t(bytes[payloadEnd + 3]) << 24);
        uint32_t actualCrc = hx_crc32_bytes(bytes.data(), payloadEnd);
        if (actualCrc != expectedCrc) {
            hx_raise(rt, "ErreurSerialisation", "Somme de contrôle CRC32 HXB1 invalide : données altérées.");
            return;
        }
        HxbReader rd{bytes.data(), payloadEnd, 4, ""};
        uint16_t ver = 0;
        if (!rd.readU16(ver)) { hx_raise(rt, "ErreurSerialisation", rd.err); return; }
        if (ver < minVer || ver > maxVer) {
            hx_raise(rt, "ErreurSerialisation",
                     "Version HXB1 incompatible : flux v" + std::to_string(ver) +
                     ", plage supportée [" + std::to_string(minVer) + ".." + std::to_string(maxVer) + "].");
            return;
        }
        HxVal val = hx_nul();
        if (!rd.decodeValue(val)) {
            hx_release_val(val);
            hx_raise(rt, "ErreurSerialisation", rd.err);
            return;
        }
        auto* d = new HxDict();
        HxVal k1 = hx_str_new("version"), v1 = hx_int(ver);
        HxVal k2 = hx_str_new("valeur");
        hx_dict_set(d, k1, v1); hx_dict_set(d, k2, val);
        hx_release_val(k1); hx_release_val(k2); hx_release_val(val);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "valider_schema", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "serialisation.valider_schema(valeur, schema) attend 2 arguments."); return; }
        hx_assign_out(out, validateAgainstSchema(a[0], a[1]));
    });
    return hx_make_obj_val(m);
}
