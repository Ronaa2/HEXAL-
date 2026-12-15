#include "runtime/hx_internal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

static void add_fn(HxObject* mod, const std::string& name,
                   std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> fn) {
    mod->fields[name] = hx_native_fn_new(mod->class_name + "." + name, std::move(fn));
    mod->field_order.push_back(name);
}

static void add_val(HxObject* mod, const std::string& name, HxVal v) {
    mod->fields[name] = v;
    mod->field_order.push_back(name);
}

static double need_num(HxRuntimeAPI* rt, const HxVal* args, int64_t argc, int64_t idx, const char* fn) {
    if (idx >= argc) { hx_raise(rt, "ErreurValeur", std::string(fn) + "() manque un argument."); return 0; }
    double d = 0;
    if (!hx_val_as_number(args[idx], d)) { hx_raise(rt, "ErreurType", std::string(fn) + "() attend un nombre."); return 0; }
    return d;
}

static int64_t need_int(HxRuntimeAPI* rt, const HxVal* args, int64_t argc, int64_t idx, const char* fn) {
    if (idx >= argc) { hx_raise(rt, "ErreurValeur", std::string(fn) + "() manque un argument."); return 0; }
    int64_t v = 0;
    if (!hx_val_as_int(args[idx], v)) { hx_raise(rt, "ErreurType", std::string(fn) + "() attend un entier."); return 0; }
    return v;
}

static std::string need_str(HxRuntimeAPI* rt, const HxVal* args, int64_t argc, int64_t idx, const char* fn) {
    if (idx >= argc) { hx_raise(rt, "ErreurValeur", std::string(fn) + "() manque un argument."); return ""; }
    if (args[idx].kind != HX_TEXTE) { hx_raise(rt, "ErreurType", std::string(fn) + "() attend un texte."); return ""; }
    return static_cast<HxString*>(args[idx].as.obj)->data;
}

// ============================================================================
// Module: math
// ============================================================================

static std::mt19937_64& get_rng() {
    static thread_local std::mt19937_64 rng(std::random_device{}());
    return rng;
}

HxVal hx_build_mod_math(HxRuntimeAPI*) {
    auto* m = new HxObject("math", true);
    add_val(m, "PI", hx_float(3.14159265358979323846));
    add_val(m, "E", hx_float(2.71828182845904523536));
    add_val(m, "TAU", hx_float(6.28318530717958647692));
    add_val(m, "INFINI", hx_float(std::numeric_limits<double>::infinity()));

    add_fn(m, "racine", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.racine"); if (rt->has_exception) return;
        if (x < 0) { hx_raise(rt, "ErreurValeur", "racine() d'un nombre négatif."); return; }
        hx_assign_out(out, hx_float(std::sqrt(x)));
    });
    add_fn(m, "puissance", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.puissance");
        double y = rt->has_exception ? 0 : need_num(rt, a, n, 1, "math.puissance");
        if (rt->has_exception) return;
        hx_assign_out(out, hx_float(std::pow(x, y)));
    });
    add_fn(m, "abs", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "math.abs() attend 1 argument."); return; }
        if (a[0].kind == HX_ENTIER) { hx_assign_out(out, hx_int(std::llabs(a[0].as.i))); return; }
        double x = need_num(rt, a, n, 0, "math.abs"); if (rt->has_exception) return;
        hx_assign_out(out, hx_float(std::fabs(x)));
    });
    add_fn(m, "arrondi", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.arrondi"); if (rt->has_exception) return;
        if (n >= 2) {
            int64_t dec = need_int(rt, a, n, 1, "math.arrondi"); if (rt->has_exception) return;
            double f = std::pow(10.0, static_cast<double>(dec));
            hx_assign_out(out, hx_float(std::round(x * f) / f));
        } else {
            hx_assign_out(out, hx_int(static_cast<int64_t>(std::llround(x))));
        }
    });
    add_fn(m, "plancher", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.plancher"); if (rt->has_exception) return;
        hx_assign_out(out, hx_int(static_cast<int64_t>(std::floor(x))));
    });
    add_fn(m, "plafond", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.plafond"); if (rt->has_exception) return;
        hx_assign_out(out, hx_int(static_cast<int64_t>(std::ceil(x))));
    });
    add_fn(m, "tronquer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.tronquer"); if (rt->has_exception) return;
        hx_assign_out(out, hx_int(static_cast<int64_t>(std::trunc(x))));
    });
    add_fn(m, "sin", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.sin"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::sin(x))); });
    add_fn(m, "cos", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.cos"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::cos(x))); });
    add_fn(m, "tan", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.tan"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::tan(x))); });
    add_fn(m, "asin", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.asin"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::asin(x))); });
    add_fn(m, "acos", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.acos"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::acos(x))); });
    add_fn(m, "atan", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.atan"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::atan(x))); });
    add_fn(m, "atan2", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double y = need_num(rt, a, n, 0, "math.atan2");
        double x = rt->has_exception ? 0 : need_num(rt, a, n, 1, "math.atan2");
        if (!rt->has_exception) hx_assign_out(out, hx_float(std::atan2(y, x)));
    });
    add_fn(m, "log", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.log"); if (rt->has_exception) return;
        if (x <= 0) { hx_raise(rt, "ErreurValeur", "log() exige un nombre strictement positif."); return; }
        hx_assign_out(out, hx_float(std::log(x)));
    });
    add_fn(m, "log10", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.log10"); if (rt->has_exception) return;
        if (x <= 0) { hx_raise(rt, "ErreurValeur", "log10() exige un nombre strictement positif."); return; }
        hx_assign_out(out, hx_float(std::log10(x)));
    });
    add_fn(m, "log2", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.log2"); if (rt->has_exception) return;
        if (x <= 0) { hx_raise(rt, "ErreurValeur", "log2() exige un nombre strictement positif."); return; }
        hx_assign_out(out, hx_float(std::log2(x)));
    });
    add_fn(m, "exp", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.exp"); if (!rt->has_exception) hx_assign_out(out, hx_float(std::exp(x))); });
    add_fn(m, "min", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.min");
        double y = rt->has_exception ? 0 : need_num(rt, a, n, 1, "math.min");
        if (!rt->has_exception) hx_assign_out(out, (a[0].kind == HX_ENTIER && a[1].kind == HX_ENTIER) ? hx_int(std::min(a[0].as.i, a[1].as.i)) : hx_float(std::min(x, y)));
    });
    add_fn(m, "max", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.max");
        double y = rt->has_exception ? 0 : need_num(rt, a, n, 1, "math.max");
        if (!rt->has_exception) hx_assign_out(out, (a[0].kind == HX_ENTIER && a[1].kind == HX_ENTIER) ? hx_int(std::max(a[0].as.i, a[1].as.i)) : hx_float(std::max(x, y)));
    });
    add_fn(m, "borner", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        double x = need_num(rt, a, n, 0, "math.borner");
        double lo = rt->has_exception ? 0 : need_num(rt, a, n, 1, "math.borner");
        double hi = rt->has_exception ? 0 : need_num(rt, a, n, 2, "math.borner");
        if (!rt->has_exception) hx_assign_out(out, hx_float(std::clamp(x, lo, hi)));
    });
    add_fn(m, "pgcd", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t x = need_int(rt, a, n, 0, "math.pgcd");
        int64_t y = rt->has_exception ? 0 : need_int(rt, a, n, 1, "math.pgcd");
        if (!rt->has_exception) hx_assign_out(out, hx_int(std::gcd(x, y)));
    });
    add_fn(m, "ppcm", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t x = need_int(rt, a, n, 0, "math.ppcm");
        int64_t y = rt->has_exception ? 0 : need_int(rt, a, n, 1, "math.ppcm");
        if (!rt->has_exception) hx_assign_out(out, hx_int(std::lcm(x, y)));
    });
    add_fn(m, "est_nan", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.est_nan"); if (!rt->has_exception) hx_assign_out(out, hx_bool(std::isnan(x))); });
    add_fn(m, "est_infini", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.est_infini"); if (!rt->has_exception) hx_assign_out(out, hx_bool(std::isinf(x))); });
    add_fn(m, "graine", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t seed = need_int(rt, a, n, 0, "math.graine"); if (rt->has_exception) return;
        get_rng().seed(static_cast<uint64_t>(seed));
        hx_assign_out(out, hx_nul());
    });
    add_fn(m, "aleatoire", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        std::uniform_real_distribution<double> dist(0.0, 1.0);
        hx_assign_out(out, hx_float(dist(get_rng())));
    });
    add_fn(m, "aleatoire_entier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t lo = need_int(rt, a, n, 0, "math.aleatoire_entier");
        int64_t hi = rt->has_exception ? 0 : need_int(rt, a, n, 1, "math.aleatoire_entier");
        if (rt->has_exception) return;
        if (lo > hi) { hx_raise(rt, "ErreurValeur", "Borne inférieure > borne supérieure."); return; }
        std::uniform_int_distribution<int64_t> dist(lo, hi);
        hx_assign_out(out, hx_int(dist(get_rng())));
    });
    add_fn(m, "aleatoire_choix", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "aleatoire_choix() attend une liste."); return; }
        auto* l = static_cast<HxList*>(a[0].as.obj);
        if (l->items.empty()) { hx_raise(rt, "ErreurValeur", "aleatoire_choix() sur une liste vide."); return; }
        std::uniform_int_distribution<size_t> dist(0, l->items.size() - 1);
        HxVal v = l->items[dist(get_rng())]; hx_retain_val(v);
        hx_assign_out(out, v);
    });
    add_fn(m, "melanger", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "melanger() attend une liste."); return; }
        auto* l = static_cast<HxList*>(a[0].as.obj);
        std::shuffle(l->items.begin(), l->items.end(), get_rng());
        hx_assign_out(out, hx_nul());
    });
    add_fn(m, "degres", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.degres"); if (!rt->has_exception) hx_assign_out(out, hx_float(x * 180.0 / 3.14159265358979323846)); });
    add_fn(m, "radians", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) { double x = need_num(rt, a, n, 0, "math.radians"); if (!rt->has_exception) hx_assign_out(out, hx_float(x * 3.14159265358979323846 / 180.0)); });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: texte
// ============================================================================

HxVal hx_build_mod_texte(HxRuntimeAPI*) {
    auto* m = new HxObject("texte", true);
    add_fn(m, "majuscules", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.majuscules"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(hexal::utf8ToUpper(s)));
    });
    add_fn(m, "minuscules", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.minuscules"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(hexal::utf8ToLower(s)));
    });
    add_fn(m, "titre", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.titre"); if (rt->has_exception) return;
        std::string res;
        bool newWord = true;
        for (size_t i = 0; i < s.size(); ) {
            size_t len = hexal::utf8CharLen(static_cast<unsigned char>(s[i]));
            if (i + len > s.size()) len = s.size() - i;
            std::string ch = s.substr(i, len);
            if (len == 1 && std::isspace(static_cast<unsigned char>(ch[0]))) {
                res += ch; newWord = true;
            } else {
                res += newWord ? hexal::utf8ToUpper(ch) : hexal::utf8ToLower(ch);
                newWord = false;
            }
            i += len;
        }
        hx_assign_out(out, hx_str_new(res));
    });
    add_fn(m, "nettoyer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "texte.nettoyer() attend 1 argument."); return; }
        rt->method_call(rt, &a[0], "nettoyer", nullptr, 0, out);
    });
    add_fn(m, "rechercher", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "texte.rechercher() attend 2 arguments."); return; }
        rt->method_call(rt, &a[0], "trouver", &a[1], 1, out);
    });
    add_fn(m, "remplacer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 3) { hx_raise(rt, "ErreurValeur", "texte.remplacer() attend 3 arguments."); return; }
        rt->method_call(rt, &a[0], "remplacer", &a[1], 2, out);
    });
    add_fn(m, "decouper", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "texte.decouper() attend 1 ou 2 arguments."); return; }
        rt->method_call(rt, &a[0], "decouper", n >= 2 ? &a[1] : nullptr, n >= 2 ? 1 : 0, out);
    });
    add_fn(m, "joindre", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "texte.joindre() attend (liste, sep)."); return; }
        rt->method_call(rt, &a[1], "joindre", &a[0], 1, out);
    });
    add_fn(m, "contient", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "texte.contient() attend 2 arguments."); return; }
        rt->method_call(rt, &a[0], "contient", &a[1], 1, out);
    });
    add_fn(m, "commence_par", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "texte.commence_par() attend 2 arguments."); return; }
        rt->method_call(rt, &a[0], "commence_par", &a[1], 1, out);
    });
    add_fn(m, "finit_par", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "texte.finit_par() attend 2 arguments."); return; }
        rt->method_call(rt, &a[0], "finit_par", &a[1], 1, out);
    });
    add_fn(m, "inverser", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "texte.inverser() attend 1 argument."); return; }
        rt->builtin_call(rt, "inverser", a, 1, out);
    });
    add_fn(m, "repeter", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.repeter");
        int64_t k = rt->has_exception ? 0 : need_int(rt, a, n, 1, "texte.repeter");
        if (rt->has_exception) return;
        std::string r;
        for (int64_t i = 0; i < k; ++i) r += s;
        hx_assign_out(out, hx_str_new(r));
    });
    add_fn(m, "remplir_gauche", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.remplir_gauche");
        int64_t w = rt->has_exception ? 0 : need_int(rt, a, n, 1, "texte.remplir_gauche");
        std::string pad = (n >= 3 && !rt->has_exception) ? hx_val_to_string(a[2]) : " ";
        if (rt->has_exception) return;
        if (pad.empty()) pad = " ";
        size_t len = hexal::utf8Length(s);
        std::string prefix;
        while (static_cast<int64_t>(len) < w) { prefix += pad; ++len; }
        hx_assign_out(out, hx_str_new(prefix + s));
    });
    add_fn(m, "remplir_droite", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.remplir_droite");
        int64_t w = rt->has_exception ? 0 : need_int(rt, a, n, 1, "texte.remplir_droite");
        std::string pad = (n >= 3 && !rt->has_exception) ? hx_val_to_string(a[2]) : " ";
        if (rt->has_exception) return;
        if (pad.empty()) pad = " ";
        size_t len = hexal::utf8Length(s);
        std::string res = s;
        while (static_cast<int64_t>(len) < w) { res += pad; ++len; }
        hx_assign_out(out, hx_str_new(res));
    });
    add_fn(m, "code_unicode", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str(rt, a, n, 0, "texte.code_unicode"); if (rt->has_exception) return;
        if (s.empty()) { hx_raise(rt, "ErreurValeur", "code_unicode() sur une chaîne vide."); return; }
        size_t i = 0;
        hx_assign_out(out, hx_int(static_cast<int64_t>(hexal::utf8DecodeNext(s, i))));
    });
    add_fn(m, "depuis_unicode", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t cp = need_int(rt, a, n, 0, "texte.depuis_unicode"); if (rt->has_exception) return;
        if (cp < 0 || cp > 0x10FFFF) { hx_raise(rt, "ErreurValeur", "Code Unicode hors limites."); return; }
        hx_assign_out(out, hx_str_new(hexal::utf8Encode(static_cast<uint32_t>(cp))));
    });
    add_fn(m, "formater", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "texte.formater() attend au moins 1 argument."); return; }
        rt->method_call(rt, &a[0], "formater", n > 1 ? &a[1] : nullptr, n - 1, out);
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: fichiers
// ============================================================================

static fs::path path_utf8(const std::string& p) {
    return fs::u8path(p);
}

static std::string path_to_utf8(const fs::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

HxVal hx_build_mod_fichiers(HxRuntimeAPI*) {
    auto* m = new HxObject("fichiers", true);
    add_fn(m, "lire", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.lire"); if (rt->has_exception) return;
        std::ifstream f(path_utf8(p), std::ios::binary);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible de lire le fichier : '" + p + "'."); return; }
        std::ostringstream ss; ss << f.rdbuf();
        hx_assign_out(out, hx_str_new(ss.str()));
    });
    add_fn(m, "lire_lignes", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.lire_lignes"); if (rt->has_exception) return;
        std::ifstream f(path_utf8(p), std::ios::binary);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible de lire le fichier : '" + p + "'."); return; }
        auto* l = new HxList();
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            l->items.push_back(hx_str_new(line));
        }
        hx_assign_out(out, hx_make_obj_val(l));
    });
    add_fn(m, "ecrire", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.ecrire");
        std::string content = rt->has_exception ? "" : (n >= 2 ? hx_val_to_string(a[1]) : "");
        if (rt->has_exception) return;
        std::ofstream f(path_utf8(p), std::ios::binary | std::ios::trunc);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible d'écrire le fichier : '" + p + "'."); return; }
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "ajouter", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.ajouter");
        std::string content = rt->has_exception ? "" : (n >= 2 ? hx_val_to_string(a[1]) : "");
        if (rt->has_exception) return;
        std::ofstream f(path_utf8(p), std::ios::binary | std::ios::app);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible d'ouvrir en ajout : '" + p + "'."); return; }
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "existe", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.existe"); if (rt->has_exception) return;
        std::error_code ec;
        hx_assign_out(out, hx_bool(fs::exists(path_utf8(p), ec)));
    });
    add_fn(m, "est_fichier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.est_fichier"); if (rt->has_exception) return;
        std::error_code ec;
        hx_assign_out(out, hx_bool(fs::is_regular_file(path_utf8(p), ec)));
    });
    add_fn(m, "est_dossier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.est_dossier"); if (rt->has_exception) return;
        std::error_code ec;
        hx_assign_out(out, hx_bool(fs::is_directory(path_utf8(p), ec)));
    });
    add_fn(m, "supprimer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.supprimer"); if (rt->has_exception) return;
        std::error_code ec;
        bool ok = fs::remove(path_utf8(p), ec);
        if (ec) { hx_raise(rt, "ErreurFichier", "Impossible de supprimer '" + p + "': " + ec.message()); return; }
        hx_assign_out(out, hx_bool(ok));
    });
    add_fn(m, "creer_dossier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.creer_dossier"); if (rt->has_exception) return;
        std::error_code ec;
        fs::create_directories(path_utf8(p), ec);
        if (ec) { hx_raise(rt, "ErreurFichier", "Impossible de créer le dossier '" + p + "': " + ec.message()); return; }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "supprimer_dossier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.supprimer_dossier"); if (rt->has_exception) return;
        std::error_code ec;
        auto count = fs::remove_all(path_utf8(p), ec);
        if (ec) { hx_raise(rt, "ErreurFichier", "Impossible de supprimer le dossier '" + p + "': " + ec.message()); return; }
        hx_assign_out(out, hx_int(static_cast<int64_t>(count)));
    });
    add_fn(m, "lister", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = (n >= 1) ? need_str(rt, a, n, 0, "fichiers.lister") : ".";
        if (rt->has_exception) return;
        std::error_code ec;
        auto* l = new HxList();
        for (const auto& entry : fs::directory_iterator(path_utf8(p), ec)) {
            l->items.push_back(hx_str_new(path_to_utf8(entry.path().filename())));
        }
        if (ec) { delete l; hx_raise(rt, "ErreurFichier", "Impossible de lister '" + p + "': " + ec.message()); return; }
        hx_assign_out(out, hx_make_obj_val(l));
    });
    add_fn(m, "copier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string src = need_str(rt, a, n, 0, "fichiers.copier");
        std::string dst = rt->has_exception ? "" : need_str(rt, a, n, 1, "fichiers.copier");
        if (rt->has_exception) return;
        std::error_code ec;
        fs::copy_file(path_utf8(src), path_utf8(dst), fs::copy_options::overwrite_existing, ec);
        if (ec) { hx_raise(rt, "ErreurFichier", "Copie échouée : " + ec.message()); return; }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "deplacer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string src = need_str(rt, a, n, 0, "fichiers.deplacer");
        std::string dst = rt->has_exception ? "" : need_str(rt, a, n, 1, "fichiers.deplacer");
        if (rt->has_exception) return;
        std::error_code ec;
        fs::rename(path_utf8(src), path_utf8(dst), ec);
        if (ec) { hx_raise(rt, "ErreurFichier", "Déplacement échoué : " + ec.message()); return; }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "taille", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.taille"); if (rt->has_exception) return;
        std::error_code ec;
        auto sz = fs::file_size(path_utf8(p), ec);
        if (ec) { hx_raise(rt, "ErreurFichier", "Impossible de lire la taille de '" + p + "'."); return; }
        hx_assign_out(out, hx_int(static_cast<int64_t>(sz)));
    });
    add_fn(m, "joindre_chemin", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        fs::path p;
        for (int64_t i = 0; i < n; ++i) p /= path_utf8(hx_val_to_string(a[i]));
        hx_assign_out(out, hx_str_new(path_to_utf8(p)));
    });
    add_fn(m, "nom_fichier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.nom_fichier"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(path_to_utf8(path_utf8(p).filename())));
    });
    add_fn(m, "dossier_parent", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.dossier_parent"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(path_to_utf8(path_utf8(p).parent_path())));
    });
    add_fn(m, "extension", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.extension"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(path_to_utf8(path_utf8(p).extension())));
    });
    add_fn(m, "chemin_absolu", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.chemin_absolu"); if (rt->has_exception) return;
        std::error_code ec;
        hx_assign_out(out, hx_str_new(path_to_utf8(fs::absolute(path_utf8(p), ec))));
    });
    add_fn(m, "metadonnees", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.metadonnees"); if (rt->has_exception) return;
        fs::path fp = path_utf8(p);
        std::error_code ec;
        if (!fs::exists(fp, ec)) { hx_raise(rt, "ErreurFichier", "Chemin introuvable : '" + p + "'."); return; }
        auto st = fs::status(fp, ec);
        bool isFile = fs::is_regular_file(st);
        bool isDir = fs::is_directory(st);
        int64_t sz = isFile ? static_cast<int64_t>(fs::file_size(fp, ec)) : 0;
        auto ft = fs::last_write_time(fp, ec);
        auto sysTp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        int64_t modEpoch = std::chrono::duration_cast<std::chrono::seconds>(sysTp.time_since_epoch()).count();
        bool readOnly = (st.permissions() & fs::perms::owner_write) == fs::perms::none;
        auto* d = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(d, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("chemin", hx_str_new(path_to_utf8(fs::absolute(fp, ec))));
        put("nom", hx_str_new(path_to_utf8(fp.filename())));
        put("extension", hx_str_new(path_to_utf8(fp.extension())));
        put("taille", hx_int(sz));
        put("est_fichier", hx_bool(isFile));
        put("est_dossier", hx_bool(isDir));
        put("lecture_seule", hx_bool(readOnly));
        put("modification", hx_int(modEpoch));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "lire_octets", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.lire_octets"); if (rt->has_exception) return;
        std::ifstream f(path_utf8(p), std::ios::binary);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible de lire le fichier binaire : '" + p + "'."); return; }
        auto* l = new HxList();
        char ch;
        while (f.get(ch)) l->items.push_back(hx_int(static_cast<unsigned char>(ch)));
        hx_assign_out(out, hx_make_obj_val(l));
    });
    add_fn(m, "ecrire_octets", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.ecrire_octets"); if (rt->has_exception) return;
        if (n < 2 || a[1].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "fichiers.ecrire_octets() attend une liste d'entiers."); return; }
        std::ofstream f(path_utf8(p), std::ios::binary | std::ios::trunc);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible d'écrire le fichier binaire : '" + p + "'."); return; }
        auto* l = static_cast<HxList*>(a[1].as.obj);
        std::vector<char> buf;
        buf.reserve(l->items.size());
        for (const auto& it : l->items) {
            int64_t b = 0; hx_val_as_int(it, b);
            buf.push_back(static_cast<char>(b & 0xFF));
        }
        if (!buf.empty()) f.write(buf.data(), static_cast<std::streamsize>(buf.size()));
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "surveiller", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.surveiller"); if (rt->has_exception) return;
        if (n < 2 || a[1].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "fichiers.surveiller(chemin, callback, [ms]) attendu."); return; }
        int64_t intervalMs = 200;
        if (n >= 3) hx_val_as_int(a[2], intervalMs);
        if (intervalMs < 20) intervalMs = 20;

        struct FileWatcher {
            std::atomic<bool> stop{false};
            std::thread th;
            ~FileWatcher() {
                stop.store(true);
                if (th.joinable()) th.join();
            }
        };
        auto* fw = new FileWatcher();
        HxVal cb = a[1];
        hx_retain_val(cb);
        HxRuntimeAPI parentRt = *rt;

        auto snapshot = [](const fs::path& target) {
            std::string sig;
            std::error_code ec;
            if (!fs::exists(target, ec)) return std::string("MISSING");
            if (fs::is_directory(target, ec)) {
                std::vector<std::string> items;
                for (const auto& e : fs::directory_iterator(target, ec)) {
                    auto t = std::chrono::duration_cast<std::chrono::milliseconds>(
                        fs::last_write_time(e.path(), ec).time_since_epoch()).count();
                    items.push_back(path_to_utf8(e.path().filename()) + ":" + std::to_string(static_cast<long long>(t)));
                }
                std::sort(items.begin(), items.end());
                for (const auto& s : items) sig += s + "|";
            } else {
                auto t = std::chrono::duration_cast<std::chrono::milliseconds>(
                    fs::last_write_time(target, ec).time_since_epoch()).count();
                auto sz = fs::file_size(target, ec);
                sig = std::to_string(static_cast<long long>(t)) + ":" + std::to_string(static_cast<unsigned long long>(sz));
            }
            return sig;
        };

        std::string prevSig = snapshot(path_utf8(p));
        fw->th = std::thread([fw, p, intervalMs, cb, parentRt, prevSig, snapshot]() mutable {
            HxRuntimeAPI thRt = parentRt;
            thRt.has_exception = 0;
            thRt.thread_ctx = new HxThreadCtx();
            while (!fw->stop.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(intervalMs));
                if (fw->stop.load()) break;
                std::string curSig = snapshot(path_utf8(p));
                if (curSig != prevSig) {
                    prevSig = curSig;
                    HxVal arg = hx_str_new(p);
                    HxVal ign = hx_nul();
                    thRt.has_exception = 0;
                    thRt.call_val(&thRt, &cb, &arg, 1, &ign);
                    hx_release_val(arg);
                    hx_release_val(ign);
                }
            }
            hx_release_val(cb);
            delete static_cast<HxThreadCtx*>(thRt.thread_ctx);
        });

        auto* h = new HxHandleObj(
            "SurveillantFichier", fw,
            [](void* ptr) { delete static_cast<FileWatcher*>(ptr); },
            [](HxRuntimeAPI*, void* ptr, const char*, const char* meth, const HxVal*, int64_t, HxVal* rout) -> int {
                auto* w = static_cast<FileWatcher*>(ptr);
                std::string mm(meth);
                if (mm == "arreter" || mm == "fermer") {
                    w->stop.store(true);
                    if (w->th.joinable()) w->th.join();
                    hx_assign_out(rout, hx_bool(true));
                    return 1;
                }
                if (mm == "est_actif") {
                    hx_assign_out(rout, hx_bool(!w->stop.load()));
                    return 1;
                }
                return 0;
            },
            nullptr, nullptr);
        hx_assign_out(out, hx_make_obj_val(h));
    });
    add_fn(m, "lire_async", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.lire_async"); if (rt->has_exception) return;
        auto* task = new HxTask();
        task->worker = std::thread([task, p]() {
            std::ifstream f(path_utf8(p), std::ios::binary);
            std::lock_guard<std::mutex> lk(task->mtx);
            if (!f) {
                auto* err = new HxError("ErreurFichier", "Impossible de lire le fichier : '" + p + "'.");
                task->had_error = true;
                task->error = hx_make_obj_val(err);
            } else {
                std::ostringstream ss; ss << f.rdbuf();
                task->result = hx_str_new(ss.str());
            }
            task->finished = true;
            task->cv.notify_all();
        });
        hx_assign_out(out, hx_make_obj_val(task));
    });
    add_fn(m, "ecrire_async", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "fichiers.ecrire_async");
        std::string content = (n >= 2 && !rt->has_exception) ? hx_val_to_string(a[1]) : "";
        if (rt->has_exception) return;
        auto* task = new HxTask();
        task->worker = std::thread([task, p, content]() {
            std::ofstream f(path_utf8(p), std::ios::binary | std::ios::trunc);
            std::lock_guard<std::mutex> lk(task->mtx);
            if (!f) {
                auto* err = new HxError("ErreurFichier", "Impossible d'écrire le fichier : '" + p + "'.");
                task->had_error = true;
                task->error = hx_make_obj_val(err);
            } else {
                f.write(content.data(), static_cast<std::streamsize>(content.size()));
                task->result = hx_bool(true);
            }
            task->finished = true;
            task->cv.notify_all();
        });
        hx_assign_out(out, hx_make_obj_val(task));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: systeme
// ============================================================================

HxVal hx_build_mod_systeme(HxRuntimeAPI*) {
    auto* m = new HxObject("systeme", true);
    add_fn(m, "arguments", [](HxRuntimeAPI* rt, const HxVal*, int64_t, HxVal* out) {
        auto* gs = hx_gs(rt);
        auto* l = new HxList();
        for (const auto& s : gs->cli_args) l->items.push_back(hx_str_new(s));
        hx_assign_out(out, hx_make_obj_val(l));
    });
    add_fn(m, "env", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string key = need_str(rt, a, n, 0, "systeme.env"); if (rt->has_exception) return;
        std::string def = n >= 2 ? hx_val_to_string(a[1]) : "";
        const char* val = std::getenv(key.c_str());
        hx_assign_out(out, hx_str_new(val ? std::string(val) : def));
    });
    add_fn(m, "definir_env", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string key = need_str(rt, a, n, 0, "systeme.definir_env");
        std::string val = rt->has_exception ? "" : (n >= 2 ? hx_val_to_string(a[1]) : "");
        if (rt->has_exception) return;
#ifdef _WIN32
        _putenv_s(key.c_str(), val.c_str());
#else
        setenv(key.c_str(), val.c_str(), 1);
#endif
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "os", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#ifdef _WIN32
        hx_assign_out(out, hx_str_new("windows"));
#elif defined(__APPLE__)
        hx_assign_out(out, hx_str_new("macos"));
#else
        hx_assign_out(out, hx_str_new("linux"));
#endif
    });
    add_fn(m, "architecture", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#if defined(_M_X64) || defined(__x86_64__)
        hx_assign_out(out, hx_str_new("x86_64"));
#elif defined(_M_ARM64) || defined(__aarch64__)
        hx_assign_out(out, hx_str_new("arm64"));
#else
        hx_assign_out(out, hx_str_new("inconnue"));
#endif
    });
    add_fn(m, "dossier_courant", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        std::error_code ec;
        hx_assign_out(out, hx_str_new(path_to_utf8(fs::current_path(ec))));
    });
    add_fn(m, "changer_dossier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "systeme.changer_dossier"); if (rt->has_exception) return;
        std::error_code ec;
        fs::current_path(path_utf8(p), ec);
        if (ec) { hx_raise(rt, "ErreurSysteme", "Impossible de changer de dossier : " + ec.message()); return; }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "quitter", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal*) {
        int code = 0;
        if (n >= 1) { int64_t v = 0; if (hx_val_as_int(a[0], v)) code = static_cast<int>(v); }
        std::exit(code);
    });
    add_fn(m, "dormir", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t ms = need_int(rt, a, n, 0, "systeme.dormir"); if (rt->has_exception) return;
        if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        hx_assign_out(out, hx_nul());
    });
    add_fn(m, "horodatage", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        double sec = std::chrono::duration<double>(now).count();
        hx_assign_out(out, hx_float(sec));
    });
    add_fn(m, "horodatage_ms", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
        hx_assign_out(out, hx_int(ms));
    });
    add_fn(m, "date_heure", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        std::time_t t = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        char iso[64];
        std::snprintf(iso, sizeof(iso), "%04d-%02d-%02dT%02d:%02d:%02d",
                      tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        auto* d = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(d, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("annee", hx_int(tm.tm_year + 1900));
        put("mois", hx_int(tm.tm_mon + 1));
        put("jour", hx_int(tm.tm_mday));
        put("heure", hx_int(tm.tm_hour));
        put("minute", hx_int(tm.tm_min));
        put("seconde", hx_int(tm.tm_sec));
        put("iso", hx_str_new(iso));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "executer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string cmd = need_str(rt, a, n, 0, "systeme.executer"); if (rt->has_exception) return;
        std::string output;
        int exitCode = 0;
#ifdef _WIN32
        FILE* pipe = _popen((cmd + " 2>&1").c_str(), "r");
#else
        FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
#endif
        if (!pipe) { hx_raise(rt, "ErreurSysteme", "Impossible de lancer la commande."); return; }
        char buf[1024];
        while (std::fgets(buf, sizeof(buf), pipe)) output += buf;
#ifdef _WIN32
        exitCode = _pclose(pipe);
#else
        exitCode = pclose(pipe);
#endif
        auto* d = new HxDict();
        HxVal k1 = hx_str_new("code"), v1 = hx_int(exitCode);
        HxVal k2 = hx_str_new("sortie"), v2 = hx_str_new(output);
        hx_dict_set(d, k1, v1); hx_dict_set(d, k2, v2);
        hx_release_val(k1); hx_release_val(v1); hx_release_val(k2); hx_release_val(v2);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "infos_materiel", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto* d = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(d, kv, v); hx_release_val(kv); hx_release_val(v); };
        unsigned int cores = std::thread::hardware_concurrency();
        if (cores == 0) cores = 1;
        put("coeurs_cpu", hx_int(static_cast<int64_t>(cores)));
        int64_t totalMb = 0, freeMb = 0;
#ifdef _WIN32
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            totalMb = static_cast<int64_t>(ms.ullTotalPhys / (1024ULL * 1024ULL));
            freeMb = static_cast<int64_t>(ms.ullAvailPhys / (1024ULL * 1024ULL));
        }
#elif defined(__linux__)
        std::ifstream mi("/proc/meminfo");
        std::string line;
        while (std::getline(mi, line)) {
            if (line.rfind("MemTotal:", 0) == 0) {
                std::istringstream iss(line.substr(9)); int64_t kb = 0; iss >> kb; totalMb = kb / 1024;
            } else if (line.rfind("MemAvailable:", 0) == 0) {
                std::istringstream iss(line.substr(13)); int64_t kb = 0; iss >> kb; freeMb = kb / 1024;
            }
        }
#endif
        put("memoire_totale_mo", hx_int(totalMb));
        put("memoire_libre_mo", hx_int(freeMb));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "utilisateur", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        const char* u = std::getenv("USERNAME");
        if (!u) u = std::getenv("USER");
        hx_assign_out(out, hx_str_new(u ? std::string(u) : "inconnu"));
    });
    add_fn(m, "repertoires", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        const char* home = std::getenv("USERPROFILE");
        if (!home) home = std::getenv("HOME");
        fs::path hp = home ? fs::path(home) : fs::current_path();
        std::error_code ec;
        fs::path tmp = fs::temp_directory_path(ec);
        const char* appData = std::getenv("APPDATA");
        fs::path dataDir = appData ? fs::path(appData) : (hp / ".local" / "share");
        auto* d = new HxDict();
        auto put = [&](const char* k, const fs::path& p) {
            HxVal kv = hx_str_new(k), vv = hx_str_new(path_to_utf8(p));
            hx_dict_set(d, kv, vv); hx_release_val(kv); hx_release_val(vv);
        };
        put("accueil", hp);
        put("bureau", hp / "Desktop");
        put("documents", hp / "Documents");
        put("telechargements", hp / "Downloads");
        put("temporaire", tmp);
        put("donnees", dataDir);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "pid", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#ifdef _WIN32
        hx_assign_out(out, hx_int(static_cast<int64_t>(GetCurrentProcessId())));
#else
        hx_assign_out(out, hx_int(static_cast<int64_t>(getpid())));
#endif
    });
    add_fn(m, "permissions", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "systeme.permissions"); if (rt->has_exception) return;
        std::error_code ec;
        auto st = fs::status(path_utf8(p), ec);
        if (ec || !fs::exists(st)) { hx_raise(rt, "ErreurFichier", "Chemin introuvable : '" + p + "'."); return; }
        auto pr = st.permissions();
        auto* d = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(d, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("lecture", hx_bool((pr & fs::perms::owner_read) != fs::perms::none));
        put("ecriture", hx_bool((pr & fs::perms::owner_write) != fs::perms::none));
        put("execution", hx_bool((pr & fs::perms::owner_exec) != fs::perms::none));
        put("mode", hx_int(static_cast<int64_t>(static_cast<unsigned>(pr) & 0777)));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "definir_permissions", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str(rt, a, n, 0, "systeme.definir_permissions"); if (rt->has_exception) return;
        if (n < 2) { hx_raise(rt, "ErreurValeur", "systeme.definir_permissions(chemin, lecture_seule_ou_mode) attendu."); return; }
        std::error_code ec;
        if (a[1].kind == HX_BOOL) {
            bool ro = a[1].as.i != 0;
            fs::permissions(path_utf8(p), fs::perms::owner_write,
                            ro ? fs::perm_options::remove : fs::perm_options::add, ec);
        } else {
            int64_t mode = 0; hx_val_as_int(a[1], mode);
            fs::permissions(path_utf8(p), static_cast<fs::perms>(mode & 0777), fs::perm_options::replace, ec);
        }
        if (ec) { hx_raise(rt, "ErreurSysteme", "Impossible de modifier les permissions : " + ec.message()); return; }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "stats_memoire", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        int64_t allocs = 0, frees = 0, active = 0, peak = 0;
        hx_mem_get_stats(&allocs, &frees, &active, &peak);
        auto* d = new HxDict();
        auto put = [&](const char* k, int64_t v) { HxVal kv = hx_str_new(k); HxVal vv = hx_int(v); hx_dict_set(d, kv, vv); hx_release_val(kv); };
        put("allocations", allocs);
        put("liberations", frees);
        put("objets_actifs", active);
        put("pic_objets", peak);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "collecter_cycles", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        hx_assign_out(out, hx_int(hx_collect_cycles()));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: journal
// ============================================================================

static int log_rank(const std::string& lvl) {
    if (lvl == "DEBOGUER" || lvl == "DEBUG") return 0;
    if (lvl == "INFO") return 1;
    if (lvl == "AVERTIR" || lvl == "WARN") return 2;
    if (lvl == "ERREUR" || lvl == "ERROR") return 3;
    return 4;
}

static void emit_log(HxRuntimeAPI* rt, const std::string& lvl, const std::string& msg) {
    auto* gs = hx_gs(rt);
    std::lock_guard<std::mutex> lk(gs->mtx);
    if (log_rank(lvl) < log_rank(gs->log_level)) return;
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char ts[32];
    std::snprintf(ts, sizeof(ts), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    std::string line = std::string("[") + ts + "] [" + lvl + "] " + msg + "\n";
    if (!gs->log_file.empty()) {
        std::ofstream f(path_utf8(gs->log_file), std::ios::binary | std::ios::app);
        if (f) f << line;
    } else {
        std::cerr << line;
    }
}

HxVal hx_build_mod_journal(HxRuntimeAPI*) {
    auto* m = new HxObject("journal", true);
    add_fn(m, "configurer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* gs = hx_gs(rt);
        std::lock_guard<std::mutex> lk(gs->mtx);
        if (n >= 1) gs->log_level = hexal::utf8ToUpper(hx_val_to_string(a[0]));
        if (n >= 2) gs->log_file = hx_val_to_string(a[1]);
        hx_assign_out(out, hx_nul());
    });
    auto reg = [&](const char* fn, const char* lvl) {
        add_fn(m, fn, [lvl](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
            std::string msg;
            for (int64_t i = 0; i < n; ++i) { if (i) msg += " "; msg += hx_val_to_string(a[i]); }
            emit_log(rt, lvl, msg);
            hx_assign_out(out, hx_nul());
        });
    };
    reg("deboguer", "DEBOGUER");
    reg("info", "INFO");
    reg("avertir", "AVERTIR");
    reg("erreur", "ERREUR");
    reg("critique", "CRITIQUE");
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: tests
// ============================================================================

HxVal hx_build_mod_tests(HxRuntimeAPI*) {
    auto* m = new HxObject("tests", true);
    add_fn(m, "affirmer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "tests.affirmer() attend au moins 1 argument."); return; }
        if (!hx_val_is_truthy(a[0])) {
            hx_raise(rt, "ErreurAssertion", n >= 2 ? hx_val_to_string(a[1]) : "Assertion échouée.");
            return;
        }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "affirmer_egal", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "tests.affirmer_egal() attend 2 arguments."); return; }
        if (!hx_val_equals(a[0], a[1])) {
            std::string extra = n >= 3 ? (" — " + hx_val_to_string(a[2])) : "";
            hx_raise(rt, "ErreurAssertion",
                     "Égalité attendue : " + hx_val_to_string(a[0], true) + " != " + hx_val_to_string(a[1], true) + extra);
            return;
        }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "affirmer_different", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "tests.affirmer_different() attend 2 arguments."); return; }
        if (hx_val_equals(a[0], a[1])) {
            std::string extra = n >= 3 ? (" — " + hx_val_to_string(a[2])) : "";
            hx_raise(rt, "ErreurAssertion",
                     "Valeurs différentes attendues, mais toutes deux valent " + hx_val_to_string(a[0], true) + extra);
            return;
        }
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "affirmer_erreur", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "tests.affirmer_erreur() attend une fonction."); return; }
        std::string wanted = n >= 2 ? hx_val_to_string(a[1]) : "";
        HxVal res = hx_nul();
        rt->call_val(rt, &a[0], nullptr, 0, &res);
        hx_release_val(res);
        if (!rt->has_exception) {
            hx_raise(rt, "ErreurAssertion", "Une erreur était attendue mais aucune n'a été levée.");
            return;
        }
        HxVal err = hx_nul();
        if (!rt->catch_check(rt, wanted.c_str(), &err)) {
            HxVal actual = hx_nul();
            rt->get_exc(rt, &actual);
            rt->clear_exc(rt);
            std::string got = hx_type_name(actual);
            hx_release_val(actual);
            hx_raise(rt, "ErreurAssertion", "Type d'erreur attendu '" + wanted + "', obtenu '" + got + "'.");
            return;
        }
        hx_release_val(err);
        hx_assign_out(out, hx_bool(true));
    });
    return hx_make_obj_val(m);
}
