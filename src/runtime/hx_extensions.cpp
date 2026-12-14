#include "runtime/hx_internal.hpp"
#include "runtime/hx_gui_abi.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#else
#include <dlfcn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace fs = std::filesystem;

// ============================================================================
// Kwargs-Aware Argument Resolution Helpers
// ============================================================================

int64_t hx_arg_pos_count(const HxVal* args, int64_t argc) {
    if (!args || argc <= 0) return 0;
    if (args[argc - 1].kind == HX_KWARGS) return argc - 1;
    return argc;
}

bool hx_arg_get(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, HxVal& out) {
    if (!args || argc <= 0) return false;
    int64_t posCount = hx_arg_pos_count(args, argc);
    if (pos_idx >= 0 && pos_idx < posCount) {
        out = args[pos_idx];
        hx_retain_val(out);
        return true;
    }
    if (kw_name && kw_name[0] && posCount < argc && args[argc - 1].kind == HX_KWARGS) {
        auto* d = static_cast<HxDict*>(args[argc - 1].as.obj);
        HxVal key = hx_str_new(kw_name);
        bool ok = hx_dict_get(d, key, out);
        hx_release_val(key);
        return ok;
    }
    return false;
}

std::string hx_arg_str(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, const std::string& def) {
    HxVal v = hx_nul();
    if (!hx_arg_get(args, argc, pos_idx, kw_name, v)) return def;
    std::string s = hx_val_to_string(v, false);
    hx_release_val(v);
    return s;
}

int64_t hx_arg_int(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, int64_t def) {
    HxVal v = hx_nul();
    if (!hx_arg_get(args, argc, pos_idx, kw_name, v)) return def;
    int64_t r = def;
    hx_val_as_int(v, r);
    hx_release_val(v);
    return r;
}

double hx_arg_num(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, double def) {
    HxVal v = hx_nul();
    if (!hx_arg_get(args, argc, pos_idx, kw_name, v)) return def;
    double r = def;
    hx_val_as_number(v, r);
    hx_release_val(v);
    return r;
}

bool hx_arg_bool(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, bool def) {
    HxVal v = hx_nul();
    if (!hx_arg_get(args, argc, pos_idx, kw_name, v)) return def;
    bool r = hx_val_is_truthy(v);
    hx_release_val(v);
    return r;
}

// ============================================================================
// Host API Table for Pluggable Native Extensions (hexal_qt6.dll, user DLLs)
// ============================================================================

static void host_make_str(const char* utf8, int64_t len, HxVal* out) {
    std::string s = (utf8 && len >= 0) ? std::string(utf8, static_cast<size_t>(len))
                                       : (utf8 ? std::string(utf8) : std::string());
    hx_assign_out(out, hx_str_new(s));
}
static void host_make_list(const HxVal* elems, int64_t count, HxVal* out) {
    auto* l = new HxList();
    if (elems && count > 0) {
        l->items.reserve(static_cast<size_t>(count));
        for (int64_t i = 0; i < count; ++i) { HxVal c = elems[i]; hx_retain_val(c); l->items.push_back(c); }
    }
    hx_assign_out(out, hx_make_obj_val(l));
}
static void host_make_dict(const HxVal* pairs, int64_t pair_count, HxVal* out) {
    auto* d = new HxDict();
    if (pairs && pair_count > 0) {
        for (int64_t i = 0; i < pair_count; ++i) hx_dict_set(d, pairs[i * 2], pairs[i * 2 + 1]);
    }
    hx_assign_out(out, hx_make_obj_val(d));
}
static void host_make_handle(const char* type_tag, void* native_ptr,
                             HxHandleDestroyFn on_destroy, HxHandleMethodFn on_method,
                             HxHandleAttrGetFn on_attr_get, HxHandleAttrSetFn on_attr_set,
                             HxVal* out) {
    auto* h = new HxHandleObj(type_tag ? type_tag : "Handle", native_ptr, on_destroy, on_method, on_attr_get, on_attr_set);
    hx_assign_out(out, hx_make_obj_val(h));
}
static void* host_get_handle_ptr(const HxVal* v, const char* expected_tag) {
    if (!v || v->kind != HX_HANDLE || !v->as.obj) return nullptr;
    auto* h = static_cast<HxHandleObj*>(v->as.obj);
    if (expected_tag && expected_tag[0] && h->type_tag != expected_tag) return nullptr;
    return h->native_ptr;
}
static const char* host_get_handle_tag(const HxVal* v) {
    if (!v || v->kind != HX_HANDLE || !v->as.obj) return "";
    return static_cast<HxHandleObj*>(v->as.obj)->type_tag.c_str();
}
static const char* host_get_str_cstr(const HxVal* v, int64_t* out_len) {
    if (!v || v->kind != HX_TEXTE || !v->as.obj) { if (out_len) *out_len = 0; return ""; }
    auto* s = static_cast<HxString*>(v->as.obj);
    if (out_len) *out_len = static_cast<int64_t>(s->data.size());
    return s->data.c_str();
}
static void host_val_to_str(const HxVal* v, HxVal* out_str) {
    hx_assign_out(out_str, hx_str_new(v ? hx_val_to_string(*v, false) : "nul"));
}
static int64_t host_val_to_bool(const HxVal* v) { return (v && hx_val_is_truthy(*v)) ? 1 : 0; }
static int64_t host_val_to_int(const HxVal* v, int64_t* out) {
    int64_t r = 0;
    if (v && hx_val_as_int(*v, r)) { if (out) *out = r; return 1; }
    return 0;
}
static int64_t host_val_to_double(const HxVal* v, double* out) {
    double r = 0.0;
    if (v && hx_val_as_number(*v, r)) { if (out) *out = r; return 1; }
    return 0;
}
static int64_t host_list_len(const HxVal* v) {
    if (!v || v->kind != HX_LISTE || !v->as.obj) return 0;
    return static_cast<int64_t>(static_cast<HxList*>(v->as.obj)->items.size());
}
static int64_t host_list_get(const HxVal* v, int64_t idx, HxVal* out) {
    if (!v || v->kind != HX_LISTE || !v->as.obj) return 0;
    auto* l = static_cast<HxList*>(v->as.obj);
    if (idx < 0 || static_cast<size_t>(idx) >= l->items.size()) return 0;
    HxVal c = l->items[static_cast<size_t>(idx)]; hx_retain_val(c);
    hx_assign_out(out, c);
    return 1;
}
static void host_list_push(const HxVal* v, const HxVal* item) {
    if (!v || v->kind != HX_LISTE || !v->as.obj || !item) return;
    HxVal c = *item; hx_retain_val(c);
    static_cast<HxList*>(v->as.obj)->items.push_back(c);
}
static int64_t host_dict_len(const HxVal* v) {
    if (!v || (v->kind != HX_DICO && v->kind != HX_KWARGS) || !v->as.obj) return 0;
    return static_cast<int64_t>(static_cast<HxDict*>(v->as.obj)->entries.size());
}
static int64_t host_dict_entry(const HxVal* v, int64_t idx, HxVal* out_k, HxVal* out_v) {
    if (!v || (v->kind != HX_DICO && v->kind != HX_KWARGS) || !v->as.obj) return 0;
    auto* d = static_cast<HxDict*>(v->as.obj);
    if (idx < 0 || static_cast<size_t>(idx) >= d->entries.size()) return 0;
    HxVal k = d->entries[static_cast<size_t>(idx)].first;
    HxVal val = d->entries[static_cast<size_t>(idx)].second;
    hx_retain_val(k); hx_retain_val(val);
    if (out_k) hx_assign_out(out_k, k); else hx_release_val(k);
    if (out_v) hx_assign_out(out_v, val); else hx_release_val(val);
    return 1;
}
static int64_t host_dict_get_str(const HxVal* v, const char* key, HxVal* out) {
    if (!v || (v->kind != HX_DICO && v->kind != HX_KWARGS) || !v->as.obj || !key) return 0;
    HxVal k = hx_str_new(key);
    HxVal r = hx_nul();
    bool ok = hx_dict_get(static_cast<HxDict*>(v->as.obj), k, r);
    hx_release_val(k);
    if (ok && out) hx_assign_out(out, r); else hx_release_val(r);
    return ok ? 1 : 0;
}
static void host_dict_set_str(const HxVal* v, const char* key, const HxVal* val) {
    if (!v || (v->kind != HX_DICO && v->kind != HX_KWARGS) || !v->as.obj || !key || !val) return;
    HxVal k = hx_str_new(key);
    hx_dict_set(static_cast<HxDict*>(v->as.obj), k, *val);
    hx_release_val(k);
}
static int64_t host_arg_pos_count(const HxVal* args, int64_t argc) {
    return hx_arg_pos_count(args, argc);
}
static int64_t host_arg_get(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, HxVal* out) {
    HxVal v = hx_nul();
    if (!hx_arg_get(args, argc, pos_idx, kw_name, v)) return 0;
    if (out) hx_assign_out(out, v); else hx_release_val(v);
    return 1;
}
static void host_retain(const HxVal* v) { if (v) hx_retain_val(*v); }
static void host_release(HxVal* v) { if (v) hx_release_val(*v); }
static void host_assign_out(HxVal* out, HxVal v) { hx_assign_out(out, v); }
static void host_raise_error(HxRuntimeAPI* rt, const char* err_type, const char* msg) {
    hx_raise(rt, err_type ? err_type : "Erreur", msg ? msg : "");
}
static void host_call_callback(HxRuntimeAPI* rt, const HxVal* fn_val, const HxVal* args, int64_t argc, HxVal* out) {
    if (!rt || !fn_val) return;
    HxVal tmp = hx_nul();
    rt->call_val(rt, fn_val, args, argc, out ? out : &tmp);
    hx_release_val(tmp);
}
static void host_make_module_obj(const char* mod_name, HxVal* out_mod) {
    auto* m = new HxObject(mod_name ? mod_name : "extension", true);
    hx_assign_out(out_mod, hx_make_obj_val(m));
}
static void host_module_add_fn(const HxVal* mod, const char* fn_name, HxExtModuleFn fn) {
    if (!mod || mod->kind != HX_OBJET || !mod->as.obj || !fn_name || !fn) return;
    auto* o = static_cast<HxObject*>(mod->as.obj);
    std::string n = fn_name;
    o->fields[n] = hx_native_fn_new(o->class_name + "." + n, [fn](HxRuntimeAPI* rt, const HxVal* a, int64_t c, HxVal* out) {
        fn(rt, a, c, out);
    });
    o->field_order.push_back(n);
}
static void host_module_add_val(const HxVal* mod, const char* val_name, const HxVal* val) {
    if (!mod || mod->kind != HX_OBJET || !mod->as.obj || !val_name || !val) return;
    auto* o = static_cast<HxObject*>(mod->as.obj);
    HxVal c = *val; hx_retain_val(c);
    o->fields[val_name] = c;
    o->field_order.push_back(val_name);
}

const HxHostAPI* hx_get_host_api() {
    static const HxHostAPI api = {
        HX_EXT_ABI_VERSION, 0,
        host_make_str, host_make_list, host_make_dict,
        host_make_handle, host_get_handle_ptr, host_get_handle_tag,
        host_get_str_cstr, host_val_to_str, host_val_to_bool, host_val_to_int, host_val_to_double,
        host_list_len, host_list_get, host_list_push,
        host_dict_len, host_dict_entry, host_dict_get_str, host_dict_set_str,
        host_arg_pos_count, host_arg_get,
        host_retain, host_release, host_assign_out, host_raise_error,
        host_call_callback,
        host_make_module_obj, host_module_add_fn, host_module_add_val
    };
    return &api;
}

// ============================================================================
// Dynamic Qt 6 / Extension Plugin Loader
// ============================================================================

static std::mutex g_extMtx;
static std::vector<HxExtGetModuleFn> g_extLoaders;
static std::vector<void(*)()> g_extShutdowns;
static bool g_qtAttempted = false;
static bool g_3dAttempted = false;
static std::string g_last3dError;

#ifndef _WIN32
static fs::path get_posix_exe_dir() {
    std::error_code ec;
#ifdef __APPLE__
    uint32_t sz = 0;
    _NSGetExecutablePath(nullptr, &sz);
    if (sz > 0) {
        std::string buf(sz, '\0');
        if (_NSGetExecutablePath(buf.data(), &sz) == 0) {
            return fs::weakly_canonical(fs::path(buf.c_str()), ec).parent_path();
        }
    }
#else
    auto p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec && !p.empty()) return p.parent_path();
#endif
    return fs::current_path(ec);
}
#endif

static bool load_plugin_by_name(const char* winName, const char* soName, const char* dylibName, std::string* outErr = nullptr) {
#ifdef _WIN32
    wchar_t exeBuf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    fs::path exeDir = fs::path(exeBuf).parent_path();
    std::vector<fs::path> candidates = {
        exeDir / winName,
        exeDir / "qt" / winName,
        exeDir / "build" / "Release" / winName,
        fs::current_path() / winName,
        fs::current_path() / "build" / "Release" / winName
    };
    if (const char* envHome = std::getenv("HEXAL_HOME")) {
        candidates.push_back(fs::u8path(envHome) / winName);
        candidates.push_back(fs::u8path(envHome) / "qt" / winName);
    }
    {
        wchar_t foundExe[MAX_PATH]{};
        if (SearchPathW(nullptr, L"hexal.exe", nullptr, MAX_PATH, foundExe, nullptr) > 0) {
            fs::path hdir = fs::path(foundExe).parent_path();
            candidates.push_back(hdir / winName);
            candidates.push_back(hdir / "qt" / winName);
        }
    }
    HMODULE hMod = nullptr;
    DWORD lastErrCode = 0;
    fs::path triedExisting;
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(c, ec)) {
            triedExisting = c;
            hMod = LoadLibraryW(c.wstring().c_str());
            if (hMod) break;
            lastErrCode = GetLastError();
        }
    }
    if (!hMod) {
        hMod = LoadLibraryA(winName);
        if (!hMod && lastErrCode == 0) lastErrCode = GetLastError();
    }
    if (hMod) {
        auto fn = reinterpret_cast<HxExtGetModuleFn>(GetProcAddress(hMod, "hx_extension_get_module"));
        if (fn) g_extLoaders.push_back(fn);
        auto sh = reinterpret_cast<void(*)()>(GetProcAddress(hMod, "hx_extension_shutdown"));
        if (sh) g_extShutdowns.push_back(sh);
        return fn != nullptr;
    }
    if (outErr) {
        if (!triedExisting.empty()) {
            *outErr = std::string("La bibliothèque '") + triedExisting.string() +
                      "' a été trouvée mais n'a pas pu être chargée (code Windows " + std::to_string(lastErrCode) +
                      " — vérifiez les DLL Qt 6 / OpenGL dans le dossier qt/ ou lancez 'hexal diagnostic').";
        } else {
            *outErr = std::string("Bibliothèque native '") + winName +
                      "' introuvable à côté de hexal.exe (" + exeDir.string() +
                      "). Vérifiez votre installation avec 'hexal diagnostic' ou réinstallez HEXAL 3.1.0.";
        }
    }
    (void)soName; (void)dylibName;
    return false;
#else
    fs::path exeDir = get_posix_exe_dir();
    std::vector<std::string> names;
    auto pushPair = [&](const fs::path& base) {
        names.push_back((base / soName).string());
        names.push_back((base / dylibName).string());
    };
    pushPair(exeDir);
    pushPair(exeDir / "build");
    pushPair(exeDir.parent_path() / "lib");
    pushPair(exeDir.parent_path() / "lib" / "hexal");
    pushPair(exeDir.parent_path() / "Frameworks");
    if (const char* envHome = std::getenv("HEXAL_HOME")) {
        pushPair(fs::path(envHome));
        pushPair(fs::path(envHome) / "lib");
    }
    names.push_back(std::string("./") + soName);
    names.push_back(std::string("./") + dylibName);
    names.push_back(std::string("./build/") + soName);
    names.push_back(std::string("./build/") + dylibName);
    names.push_back(soName);
    names.push_back(dylibName);
    std::string lastDlErr;
    for (const auto& n : names) {
        void* h = dlopen(n.c_str(), RTLD_LAZY);
        if (h) {
            auto fn = reinterpret_cast<HxExtGetModuleFn>(dlsym(h, "hx_extension_get_module"));
            if (fn) {
                g_extLoaders.push_back(fn);
                auto sh = reinterpret_cast<void(*)()>(dlsym(h, "hx_extension_shutdown"));
                if (sh) g_extShutdowns.push_back(sh);
                return true;
            }
        } else if (const char* e = dlerror()) {
            lastDlErr = e;
        }
    }
    if (outErr) {
        *outErr = std::string("Impossible de charger le moteur natif ('") + soName + "' / '" + dylibName +
                  "') depuis " + exeDir.string() +
                  (lastDlErr.empty() ? "" : (" — dlopen: " + lastDlErr)) +
                  ". Vérifiez les bibliothèques Qt 6 / OpenGL avec 'hexal diagnostic'.";
    }
    (void)winName;
    return false;
#endif
}

static void try_load_qt_dll() {
    if (g_qtAttempted) return;
    g_qtAttempted = true;

#ifdef _WIN32
    // Locate directory of current executable
    wchar_t exeBuf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    fs::path exeDir = fs::path(exeBuf).parent_path();

    // Configure DLL directories for Qt6 runtime (bundled qt/, exeDir, HEXAL_QT_DIR, C:\Qt\6.8.3\msvc2022_64\bin)
    std::vector<fs::path> qtBinDirs;
    qtBinDirs.push_back(exeDir);
    qtBinDirs.push_back(exeDir / "qt");
    if (const char* envQt = std::getenv("HEXAL_QT_DIR")) {
        qtBinDirs.push_back(fs::u8path(envQt) / "bin");
        qtBinDirs.push_back(fs::u8path(envQt));
    }
    if (const char* envHome = std::getenv("HEXAL_HOME")) {
        qtBinDirs.push_back(fs::u8path(envHome));
        qtBinDirs.push_back(fs::u8path(envHome) / "qt");
    }
    {
        wchar_t foundExe[MAX_PATH]{};
        if (SearchPathW(nullptr, L"hexal.exe", nullptr, MAX_PATH, foundExe, nullptr) > 0) {
            fs::path hdir = fs::path(foundExe).parent_path();
            qtBinDirs.push_back(hdir);
            qtBinDirs.push_back(hdir / "qt");
        }
    }
    qtBinDirs.push_back(L"C:\\Qt\\6.8.3\\msvc2022_64\\bin");

    // Prepend existing Qt bin dirs to Win32 process PATH (SetEnvironmentVariableW updates kernel env visible to /MD Qt6 DLLs!)
    std::wstring extraPath;
    bool pluginSet = (GetEnvironmentVariableW(L"QT_PLUGIN_PATH", nullptr, 0) > 0);
    bool qmlSet = (GetEnvironmentVariableW(L"QML2_IMPORT_PATH", nullptr, 0) > 0);
    for (const auto& d : qtBinDirs) {
        std::error_code ec;
        if (fs::is_directory(d, ec)) {
            if (!extraPath.empty()) extraPath += L";";
            extraPath += d.wstring();
            // Auto-configure QT_PLUGIN_PATH / QML2_IMPORT_PATH ONLY when a real Qt `platforms/` folder exists!
            // (Avoid mistaking HEXAL's own user `plugins/` directory for a Qt plugins directory.)
            fs::path plugDir;
            if (fs::is_directory(d / "plugins" / "platforms", ec)) plugDir = d / "plugins";
            else if (fs::is_directory(d / "platforms", ec)) plugDir = d;
            else if (fs::is_directory(d.parent_path() / "plugins" / "platforms", ec)) plugDir = d.parent_path() / "plugins";
            if (!plugDir.empty() && !pluginSet) {
                SetEnvironmentVariableW(L"QT_PLUGIN_PATH", plugDir.wstring().c_str());
                _wputenv_s(L"QT_PLUGIN_PATH", plugDir.wstring().c_str());
                pluginSet = true;
            }
            fs::path qmlDir;
            if (fs::is_directory(d / "qml", ec)) qmlDir = d / "qml";
            else if (fs::is_directory(d.parent_path() / "qml", ec)) qmlDir = d.parent_path() / "qml";
            if (!qmlDir.empty() && !qmlSet) {
                SetEnvironmentVariableW(L"QML2_IMPORT_PATH", qmlDir.wstring().c_str());
                SetEnvironmentVariableW(L"QML_IMPORT_PATH", qmlDir.wstring().c_str());
                _wputenv_s(L"QML2_IMPORT_PATH", qmlDir.wstring().c_str());
                qmlSet = true;
            }
        }
    }
    if (!extraPath.empty()) {
        DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0);
        std::wstring curPath(needed, L'\0');
        if (needed > 0) {
            DWORD got = GetEnvironmentVariableW(L"PATH", curPath.data(), needed);
            curPath.resize(got);
        }
        std::wstring newPath = extraPath + L";" + curPath;
        SetEnvironmentVariableW(L"PATH", newPath.c_str());
        _wputenv_s(L"PATH", newPath.c_str());
    }

    std::vector<fs::path> candidates = {
        exeDir / "hexal_qt6.dll",
        exeDir / "qt" / "hexal_qt6.dll",
        exeDir / "build" / "Release" / "hexal_qt6.dll",
        fs::current_path() / "hexal_qt6.dll",
        fs::current_path() / "build" / "Release" / "hexal_qt6.dll"
    };
    if (const char* envHome = std::getenv("HEXAL_HOME")) {
        candidates.push_back(fs::u8path(envHome) / "hexal_qt6.dll");
    }
    {
        wchar_t foundExe[MAX_PATH]{};
        if (SearchPathW(nullptr, L"hexal.exe", nullptr, MAX_PATH, foundExe, nullptr) > 0) {
            fs::path hdir = fs::path(foundExe).parent_path();
            candidates.push_back(hdir / "hexal_qt6.dll");
            candidates.push_back(hdir / "qt" / "hexal_qt6.dll");
        }
    }

    HMODULE hMod = nullptr;
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(c, ec)) {
            hMod = LoadLibraryW(c.wstring().c_str());
            if (hMod) break;
        }
    }
    if (!hMod) hMod = LoadLibraryW(L"hexal_qt6.dll");
    if (hMod) {
        auto fn = reinterpret_cast<HxExtGetModuleFn>(GetProcAddress(hMod, "hx_extension_get_module"));
        if (fn) g_extLoaders.push_back(fn);
        auto sh = reinterpret_cast<void(*)()>(GetProcAddress(hMod, "hx_extension_shutdown"));
        if (sh) g_extShutdowns.push_back(sh);
    }
#else
    load_plugin_by_name("hexal_qt6.dll", "libhexal_qt6.so", "libhexal_qt6.dylib");
#endif
}

void hx_extensions_shutdown() {
    std::vector<void(*)()> hooks;
    {
        std::lock_guard<std::mutex> lk(g_extMtx);
        hooks = g_extShutdowns;
    }
    for (auto fn : hooks) {
        if (fn) fn();
    }
}

bool hx_try_load_extension_module(HxRuntimeAPI* rt, const std::string& mod_name, HxVal& out_mod) {
    std::vector<HxExtGetModuleFn> loaders;
    std::string err3d;
    {
        std::lock_guard<std::mutex> lk(g_extMtx);
        try_load_qt_dll();
        if (mod_name == "graphique3d" && !g_3dAttempted) {
            g_3dAttempted = true;
            load_plugin_by_name("hexal_3d.dll", "libhexal_3d.so", "libhexal_3d.dylib", &g_last3dError);
        }
        err3d = g_last3dError;
        loaders = g_extLoaders;
    }
    for (auto fn : loaders) {
        if (fn(hx_get_host_api(), rt, mod_name.c_str(), &out_mod) != 0) {
            return true;
        }
    }
    if (mod_name == "graphique3d" && rt) {
        std::string msg = "Module 'graphique3d' indisponible : " +
            (err3d.empty() ? "moteur 3D natif non chargé (vérifiez hexal_3d.dll / libhexal_3d.so / Qt6OpenGL via 'hexal diagnostic')." : err3d);
        hx_raise(rt, "ErreurSysteme", msg);
    }
    return false;
}

// ============================================================================
// Helper for adding module functions
// ============================================================================

static void add_mod_fn(HxObject* mod, const std::string& name,
                       std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> fn) {
    mod->fields[name] = hx_native_fn_new(mod->class_name + "." + name, std::move(fn));
    mod->field_order.push_back(name);
}

// ============================================================================
// Module: temps (Date, Time, Chronometer, Formatting)
// ============================================================================

HxVal hx_build_mod_temps(HxRuntimeAPI*) {
    auto* m = new HxObject("temps", true);
    add_mod_fn(m, "horodatage", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        hx_assign_out(out, hx_float(std::chrono::duration<double>(now).count()));
    });
    add_mod_fn(m, "horodatage_ms", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        hx_assign_out(out, hx_int(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()));
    });
    add_mod_fn(m, "monotone_ms", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto now = std::chrono::steady_clock::now().time_since_epoch();
        hx_assign_out(out, hx_int(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()));
    });
    add_mod_fn(m, "chronometre", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        struct Chrono { std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now(); };
        auto* ch = new Chrono();
        host_make_handle(
            "Chronometre", ch,
            [](void* p) { delete static_cast<Chrono*>(p); },
            [](HxRuntimeAPI*, void* p, const char*, const char* meth, const HxVal*, int64_t, HxVal* rout) -> int {
                auto* c = static_cast<Chrono*>(p);
                std::string mm(meth);
                if (mm == "ecoule_ms") {
                    auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - c->start).count();
                    hx_assign_out(rout, hx_float(static_cast<double>(us) / 1000.0));
                    return 1;
                }
                if (mm == "ecoule_s") {
                    auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - c->start).count();
                    hx_assign_out(rout, hx_float(static_cast<double>(us) / 1000000.0));
                    return 1;
                }
                if (mm == "reinitialiser") {
                    c->start = std::chrono::steady_clock::now();
                    hx_assign_out(rout, hx_nul());
                    return 1;
                }
                return 0;
            },
            nullptr, nullptr, out);
    });
    add_mod_fn(m, "utc", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        std::time_t t = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        char iso[64];
        std::snprintf(iso, sizeof(iso), "%04d-%02d-%02dT%02d:%02d:%02dZ",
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
    add_mod_fn(m, "dormir", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        int64_t ms = hx_arg_int(a, n, 0, "ms", 0);
        if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        hx_assign_out(out, hx_nul());
    });
    add_mod_fn(m, "maintenant", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        std::time_t t = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                      tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        hx_assign_out(out, hx_str_new(buf));
    });
    add_mod_fn(m, "composants", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        double ts = hx_arg_num(a, n, 0, "horodatage", -1.0);
        std::time_t t = (ts >= 0.0) ? static_cast<std::time_t>(ts) : std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        auto* d = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(d, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("annee", hx_int(tm.tm_year + 1900));
        put("mois", hx_int(tm.tm_mon + 1));
        put("jour", hx_int(tm.tm_mday));
        put("heure", hx_int(tm.tm_hour));
        put("minute", hx_int(tm.tm_min));
        put("seconde", hx_int(tm.tm_sec));
        put("jour_semaine", hx_int(tm.tm_wday));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_mod_fn(m, "formater", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        double ts = hx_arg_num(a, n, 0, "horodatage", -1.0);
        std::string fmt = hx_arg_str(a, n, 1, "format", "%Y-%m-%d %H:%M:%S");
        std::time_t t = (ts >= 0.0) ? static_cast<std::time_t>(ts) : std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        char buf[256]{};
        std::strftime(buf, sizeof(buf), fmt.c_str(), &tm);
        hx_assign_out(out, hx_str_new(buf));
    });
    add_mod_fn(m, "ajouter_jours", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        double ts = hx_arg_num(a, n, 0, "horodatage", 0.0);
        double j = hx_arg_num(a, n, 1, "jours", 0.0);
        hx_assign_out(out, hx_float(ts + j * 86400.0));
    });
    add_mod_fn(m, "difference_secondes", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        double t1 = hx_arg_num(a, n, 0, "a", 0.0);
        double t2 = hx_arg_num(a, n, 1, "b", 0.0);
        hx_assign_out(out, hx_float(t2 - t1));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: processus (Real OS Process Launch, Poll, Wait, Kill)
// ============================================================================

struct HxProcHandle {
#ifdef _WIN32
    HANDLE hProcess = nullptr;
    DWORD pid = 0;
#else
    pid_t pid = 0;
#endif
    bool finished = false;
    int exitCode = 0;
};

static void proc_destroy(void* p) {
    auto* hp = static_cast<HxProcHandle*>(p);
#ifdef _WIN32
    if (hp->hProcess) CloseHandle(hp->hProcess);
#endif
    delete hp;
}

static int proc_method(HxRuntimeAPI* rt, void* p, const char*, const char* method,
                       const HxVal*, int64_t, HxVal* out) {
    auto* hp = static_cast<HxProcHandle*>(p);
    std::string m = method ? method : "";
    if (m == "pid") {
        hx_assign_out(out, hx_int(static_cast<int64_t>(hp->pid)));
        return 1;
    }
    if (m == "est_en_cours") {
        if (hp->finished) { hx_assign_out(out, hx_bool(false)); return 1; }
#ifdef _WIN32
        DWORD code = 0;
        if (GetExitCodeProcess(hp->hProcess, &code) && code == STILL_ACTIVE) {
            hx_assign_out(out, hx_bool(true));
        } else {
            hp->finished = true;
            hp->exitCode = static_cast<int>(code);
            hx_assign_out(out, hx_bool(false));
        }
#else
        int st = 0;
        pid_t r = waitpid(hp->pid, &st, WNOHANG);
        if (r == 0) hx_assign_out(out, hx_bool(true));
        else { hp->finished = true; hp->exitCode = WEXITSTATUS(st); hx_assign_out(out, hx_bool(false)); }
#endif
        return 1;
    }
    if (m == "attendre") {
        if (!hp->finished) {
#ifdef _WIN32
            WaitForSingleObject(hp->hProcess, INFINITE);
            DWORD code = 0;
            GetExitCodeProcess(hp->hProcess, &code);
            hp->exitCode = static_cast<int>(code);
            hp->finished = true;
#else
            int st = 0;
            waitpid(hp->pid, &st, 0);
            hp->exitCode = WEXITSTATUS(st);
            hp->finished = true;
#endif
        }
        hx_assign_out(out, hx_int(hp->exitCode));
        return 1;
    }
    if (m == "terminer") {
#ifdef _WIN32
        if (!hp->finished && hp->hProcess) TerminateProcess(hp->hProcess, 1);
#else
        if (!hp->finished && hp->pid > 0) kill(hp->pid, SIGTERM);
#endif
        hp->finished = true;
        hx_assign_out(out, hx_bool(true));
        return 1;
    }
    (void)rt;
    return 0;
}

HxVal hx_build_mod_processus(HxRuntimeAPI*) {
    auto* m = new HxObject("processus", true);
    add_mod_fn(m, "pid_courant", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#ifdef _WIN32
        hx_assign_out(out, hx_int(static_cast<int64_t>(GetCurrentProcessId())));
#else
        hx_assign_out(out, hx_int(static_cast<int64_t>(getpid())));
#endif
    });
    add_mod_fn(m, "executer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string cmd = hx_arg_str(a, n, 0, "commande", "");
        if (cmd.empty()) { hx_raise(rt, "ErreurValeur", "processus.executer() attend une commande."); return; }
        std::string output;
        int code = 0;
#ifdef _WIN32
        FILE* pipe = _popen((cmd + " 2>&1").c_str(), "r");
#else
        FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
#endif
        if (!pipe) { hx_raise(rt, "ErreurSysteme", "Impossible de lancer : " + cmd); return; }
        char buf[1024];
        while (std::fgets(buf, sizeof(buf), pipe)) output += buf;
#ifdef _WIN32
        code = _pclose(pipe);
#else
        code = pclose(pipe);
#endif
        auto* d = new HxDict();
        HxVal k1 = hx_str_new("code"), v1 = hx_int(code);
        HxVal k2 = hx_str_new("sortie"), v2 = hx_str_new(output);
        hx_dict_set(d, k1, v1); hx_dict_set(d, k2, v2);
        hx_release_val(k1); hx_release_val(v1); hx_release_val(k2); hx_release_val(v2);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_mod_fn(m, "lancer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string cmd = hx_arg_str(a, n, 0, "commande", "");
        if (cmd.empty()) { hx_raise(rt, "ErreurValeur", "processus.lancer() attend une commande."); return; }
#ifdef _WIN32
        STARTUPINFOA si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::string mutableCmd = cmd;
        if (!CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            hx_raise(rt, "ErreurSysteme", "Impossible de démarrer le processus : " + cmd);
            return;
        }
        CloseHandle(pi.hThread);
        auto* hp = new HxProcHandle();
        hp->hProcess = pi.hProcess;
        hp->pid = pi.dwProcessId;
        host_make_handle("Processus", hp, proc_destroy, proc_method, nullptr, nullptr, out);
#else
        pid_t pid = fork();
        if (pid == 0) { execl("/bin/sh", "sh", "-c", cmd.c_str(), nullptr); _exit(127); }
        if (pid < 0) { hx_raise(rt, "ErreurSysteme", "fork() a échoué."); return; }
        auto* hp = new HxProcHandle();
        hp->pid = pid;
        host_make_handle("Processus", hp, proc_destroy, proc_method, nullptr, nullptr, out);
#endif
    });
    add_mod_fn(m, "terminer", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        int64_t pid = hx_arg_int(a, n, 0, "pid", 0);
        bool ok = false;
#ifdef _WIN32
        HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
        if (h) { ok = TerminateProcess(h, 1) != 0; CloseHandle(h); }
#else
        if (pid > 0) ok = (kill(static_cast<pid_t>(pid), SIGTERM) == 0);
#endif
        hx_assign_out(out, hx_bool(ok));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: ffi (Safe Dynamic Native Library Interop + HEXAL Extension Loader)
// ============================================================================

struct HxFfiLib {
    void* handle = nullptr;
    std::string path;
};

static void ffi_destroy(void* p) {
    auto* lib = static_cast<HxFfiLib*>(p);
    if (lib->handle) {
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(lib->handle));
#else
        dlclose(lib->handle);
#endif
    }
    delete lib;
}

static void* ffi_sym(HxFfiLib* lib, const char* name) {
    if (!lib || !lib->handle || !name) return nullptr;
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib->handle), name));
#else
    return dlsym(lib->handle, name);
#endif
}

static int ffi_method(HxRuntimeAPI* rt, void* p, const char*, const char* method,
                      const HxVal* args, int64_t argc, HxVal* out) {
    auto* lib = static_cast<HxFfiLib*>(p);
    std::string m = method ? method : "";
    int64_t pc = hx_arg_pos_count(args, argc);

    if (m == "fermer") {
        if (lib->handle) {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(lib->handle));
#else
            dlclose(lib->handle);
#endif
            lib->handle = nullptr;
        }
        hx_assign_out(out, hx_bool(true));
        return 1;
    }
    if (m == "contient") {
        std::string sym = hx_arg_str(args, argc, 0, "symbole", "");
        hx_assign_out(out, hx_bool(ffi_sym(lib, sym.c_str()) != nullptr));
        return 1;
    }
    if (m == "appeler_i64") {
        if (pc < 1) { hx_raise(rt, "ErreurValeur", "appeler_i64(symbole, ...) attend un nom de symbole."); return 1; }
        std::string sym = hx_val_to_string(args[0]);
        void* fn = ffi_sym(lib, sym.c_str());
        if (!fn) { hx_raise(rt, "ErreurSysteme", "Symbole FFI introuvable : " + sym); return 1; }
        int64_t a[4] = {0, 0, 0, 0};
        for (int64_t i = 1; i < pc && i <= 4; ++i) hx_val_as_int(args[i], a[i - 1]);
        int64_t res = 0;
        switch (pc - 1) {
            case 0: res = reinterpret_cast<int64_t(*)()>(fn)(); break;
            case 1: res = reinterpret_cast<int64_t(*)(int64_t)>(fn)(a[0]); break;
            case 2: res = reinterpret_cast<int64_t(*)(int64_t, int64_t)>(fn)(a[0], a[1]); break;
            case 3: res = reinterpret_cast<int64_t(*)(int64_t, int64_t, int64_t)>(fn)(a[0], a[1], a[2]); break;
            default: res = reinterpret_cast<int64_t(*)(int64_t, int64_t, int64_t, int64_t)>(fn)(a[0], a[1], a[2], a[3]); break;
        }
        hx_assign_out(out, hx_int(res));
        return 1;
    }
    if (m == "appeler_f64") {
        if (pc < 1) { hx_raise(rt, "ErreurValeur", "appeler_f64(symbole, ...) attend un nom de symbole."); return 1; }
        std::string sym = hx_val_to_string(args[0]);
        void* fn = ffi_sym(lib, sym.c_str());
        if (!fn) { hx_raise(rt, "ErreurSysteme", "Symbole FFI introuvable : " + sym); return 1; }
        double a[4] = {0, 0, 0, 0};
        for (int64_t i = 1; i < pc && i <= 4; ++i) hx_val_as_number(args[i], a[i - 1]);
        double res = 0.0;
        switch (pc - 1) {
            case 0: res = reinterpret_cast<double(*)()>(fn)(); break;
            case 1: res = reinterpret_cast<double(*)(double)>(fn)(a[0]); break;
            case 2: res = reinterpret_cast<double(*)(double, double)>(fn)(a[0], a[1]); break;
            case 3: res = reinterpret_cast<double(*)(double, double, double)>(fn)(a[0], a[1], a[2]); break;
            default: res = reinterpret_cast<double(*)(double, double, double, double)>(fn)(a[0], a[1], a[2], a[3]); break;
        }
        hx_assign_out(out, hx_float(res));
        return 1;
    }
    return 0;
}

HxVal hx_build_mod_ffi(HxRuntimeAPI*) {
    auto* m = new HxObject("ffi", true);
    add_mod_fn(m, "charger", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = hx_arg_str(a, n, 0, "chemin", "");
        if (p.empty()) { hx_raise(rt, "ErreurValeur", "ffi.charger() attend un chemin de bibliothèque."); return; }
#ifdef _WIN32
        void* h = LoadLibraryA(p.c_str());
#else
        void* h = dlopen(p.c_str(), RTLD_LAZY);
#endif
        if (!h) { hx_raise(rt, "ErreurSysteme", "Impossible de charger la bibliothèque native : " + p); return; }
        auto* lib = new HxFfiLib{h, p};
        host_make_handle("BibFFI", lib, ffi_destroy, ffi_method, nullptr, nullptr, out);
    });
    add_mod_fn(m, "charger_extension", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = hx_arg_str(a, n, 0, "chemin", "");
        std::string modName = hx_arg_str(a, n, 1, "module", "");
#ifdef _WIN32
        HMODULE h = LoadLibraryA(p.c_str());
        auto fn = h ? reinterpret_cast<HxExtGetModuleFn>(GetProcAddress(h, "hx_extension_get_module")) : nullptr;
#else
        void* h = dlopen(p.c_str(), RTLD_LAZY);
        auto fn = h ? reinterpret_cast<HxExtGetModuleFn>(dlsym(h, "hx_extension_get_module")) : nullptr;
#endif
        if (!fn) { hx_raise(rt, "ErreurSysteme", "Extension HEXAL invalide ou introuvable : " + p); return; }
        {
            std::lock_guard<std::mutex> lk(g_extMtx);
            g_extLoaders.push_back(fn);
        }
        if (!modName.empty()) {
            HxVal mod = hx_nul();
            if (fn(hx_get_host_api(), rt, modName.c_str(), &mod)) {
                hx_assign_out(out, mod);
                return;
            }
        }
        hx_assign_out(out, hx_bool(true));
    });
    add_mod_fn(m, "version_abi", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        hx_assign_out(out, hx_int(HX_EXT_ABI_VERSION));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Pure OS Fallbacks for `presse_papiers` & `audio` (works in headless console too!)
// ============================================================================

HxVal hx_build_mod_presse_papiers_fallback(HxRuntimeAPI*) {
    auto* m = new HxObject("presse_papiers", true);
    add_mod_fn(m, "copier", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string txt = hx_arg_str(a, n, 0, "texte", "");
#ifdef _WIN32
        int wlen = MultiByteToWideChar(CP_UTF8, 0, txt.c_str(), -1, nullptr, 0);
        if (wlen > 0 && OpenClipboard(nullptr)) {
            EmptyClipboard();
            HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(wlen) * sizeof(wchar_t));
            if (hg) {
                wchar_t* dst = static_cast<wchar_t*>(GlobalLock(hg));
                MultiByteToWideChar(CP_UTF8, 0, txt.c_str(), -1, dst, wlen);
                GlobalUnlock(hg);
                SetClipboardData(CF_UNICODETEXT, hg);
            }
            CloseClipboard();
            hx_assign_out(out, hx_bool(true));
            return;
        }
#endif
        hx_assign_out(out, hx_bool(false));
    });
    add_mod_fn(m, "lire", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#ifdef _WIN32
        if (OpenClipboard(nullptr)) {
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            std::string res;
            if (h) {
                const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(h));
                if (w) {
                    int sz = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
                    if (sz > 1) {
                        res.resize(static_cast<size_t>(sz - 1));
                        WideCharToMultiByte(CP_UTF8, 0, w, -1, res.data(), sz, nullptr, nullptr);
                    }
                    GlobalUnlock(h);
                }
            }
            CloseClipboard();
            hx_assign_out(out, hx_str_new(res));
            return;
        }
#endif
        hx_assign_out(out, hx_str_new(""));
    });
    add_mod_fn(m, "vider", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#ifdef _WIN32
        if (OpenClipboard(nullptr)) { EmptyClipboard(); CloseClipboard(); hx_assign_out(out, hx_bool(true)); return; }
#endif
        hx_assign_out(out, hx_bool(false));
    });
    add_mod_fn(m, "contient_texte", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
#ifdef _WIN32
        hx_assign_out(out, hx_bool(IsClipboardFormatAvailable(CF_UNICODETEXT) != 0));
#else
        hx_assign_out(out, hx_bool(false));
#endif
    });
    return hx_make_obj_val(m);
}

HxVal hx_build_mod_audio_fallback(HxRuntimeAPI*) {
    auto* m = new HxObject("audio", true);
    add_mod_fn(m, "bip", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        int64_t freq = hx_arg_int(a, n, 0, "frequence", 440);
        int64_t dur = hx_arg_int(a, n, 1, "duree", 150);
#ifdef _WIN32
        Beep(static_cast<DWORD>(freq), static_cast<DWORD>(dur));
#else
        (void)freq; (void)dur;
#endif
        hx_assign_out(out, hx_bool(true));
    });
    add_mod_fn(m, "jouer_son", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = hx_arg_str(a, n, 0, "chemin", "");
        if (p.empty()) { hx_raise(rt, "ErreurValeur", "audio.jouer_son() attend un chemin WAV."); return; }
#ifdef _WIN32
        BOOL ok = PlaySoundA(p.c_str(), nullptr, SND_FILENAME | SND_ASYNC);
        hx_assign_out(out, hx_bool(ok != 0));
#else
        hx_assign_out(out, hx_bool(false));
#endif
    });
    return hx_make_obj_val(m);
}
