#pragma once

#include "runtime/hx_runtime.h"
#include "runtime/hx_gui_abi.h"
#include "common/utf8.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

void hx_mem_on_alloc();
void hx_mem_on_free();
void hx_mem_reset_stats();
void hx_mem_get_stats(int64_t* allocs, int64_t* frees, int64_t* active, int64_t* peak);
struct HxObjHeader;
void hx_gc_track(HxObjHeader* o);
void hx_gc_untrack(HxObjHeader* o);
int64_t hx_collect_cycles();

inline bool hx_is_gc_container_kind(HxKind k) {
    switch (k) {
        case HX_LISTE:
        case HX_DICO:
        case HX_TUPLE:
        case HX_ENSEMBLE:
        case HX_FONCTION:
        case HX_OBJET:
        case HX_ENUM:
        case HX_CELL:
        case HX_CANAL:
        case HX_TACHE:
            return true;
        default:
            return false;
    }
}

struct HxObjHeader {
    std::atomic<int64_t> refcount{1};
    HxKind kind;
    HxObjHeader* gc_prev = nullptr;
    HxObjHeader* gc_next = nullptr;
    int64_t gc_refs = 0;
    uint8_t gc_state = 0;
    bool gc_tracked = false;
    explicit HxObjHeader(HxKind k) : kind(k) {
        hx_mem_on_alloc();
        if (hx_is_gc_container_kind(k)) hx_gc_track(this);
    }
    virtual ~HxObjHeader() {
        if (gc_tracked) hx_gc_untrack(this);
        hx_mem_on_free();
    }
};

// RAII guard for HxVal inside runtime C++ functions
struct HxGuard {
    HxVal v;
    HxGuard() : v(hx_nul()) {}
    explicit HxGuard(HxVal x) : v(x) {}
    ~HxGuard();
    HxGuard(const HxGuard&) = delete;
    HxGuard& operator=(const HxGuard&) = delete;
    HxVal release_move() { HxVal r = v; v = hx_nul(); return r; }
};

void hx_retain_val(const HxVal& v);
void hx_release_val(HxVal& v);
HxVal hx_assign_out(HxVal* out, HxVal v); // releases old *out, writes v (takes ownership of v!)

struct HxString : HxObjHeader {
    std::string data;
    explicit HxString(std::string s) : HxObjHeader(HX_TEXTE), data(std::move(s)) {}
};

struct HxList : HxObjHeader {
    std::vector<HxVal> items;
    HxList() : HxObjHeader(HX_LISTE) {}
    ~HxList() override {
        for (auto& it : items) hx_release_val(it);
    }
};

struct HxDict : HxObjHeader {
    std::vector<std::pair<HxVal, HxVal>> entries;
    HxDict() : HxObjHeader(HX_DICO) {}
    ~HxDict() override {
        for (auto& kv : entries) {
            hx_release_val(kv.first);
            hx_release_val(kv.second);
        }
    }
};

struct HxTuple : HxObjHeader {
    std::vector<HxVal> items;
    HxTuple() : HxObjHeader(HX_TUPLE) {}
    ~HxTuple() override {
        for (auto& it : items) hx_release_val(it);
    }
};

struct HxSet : HxObjHeader {
    std::vector<HxVal> items;
    HxSet() : HxObjHeader(HX_ENSEMBLE) {}
    ~HxSet() override {
        for (auto& it : items) hx_release_val(it);
    }
};

struct HxClosure : HxObjHeader {
    HxCompiledFn fn = nullptr;
    std::string name;
    int64_t arity = -1;
    std::vector<HxVal> captures;
    std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> native_fn;
    HxVal bound_self = hx_nul();
    std::string bound_method;
    void* vm_cookie = nullptr;

    HxClosure() : HxObjHeader(HX_FONCTION) {}
    ~HxClosure() override {
        for (auto& c : captures) hx_release_val(c);
        hx_release_val(bound_self);
    }
};

struct HxObject : HxObjHeader {
    std::string class_name;
    bool is_module = false;
    std::unordered_map<std::string, HxVal> fields;
    std::vector<std::string> field_order;

    explicit HxObject(std::string cname, bool mod = false)
        : HxObjHeader(HX_OBJET), class_name(std::move(cname)), is_module(mod) {}
    ~HxObject() override {
        for (auto& kv : fields) hx_release_val(kv.second);
    }
};

struct HxEnumVal : HxObjHeader {
    std::string enum_name;
    std::string variant_name;
    std::vector<HxVal> payload;

    HxEnumVal(std::string en, std::string vn)
        : HxObjHeader(HX_ENUM), enum_name(std::move(en)), variant_name(std::move(vn)) {}
    ~HxEnumVal() override {
        for (auto& p : payload) hx_release_val(p);
    }
};

struct HxError : HxObjHeader {
    std::string err_type;
    std::string message;
    std::string file;
    int64_t line = 0;
    std::string trace;

    HxError(std::string t, std::string m)
        : HxObjHeader(HX_ERREUR), err_type(std::move(t)), message(std::move(m)) {}
};

struct HxCell : HxObjHeader {
    HxVal val = hx_nul();
    explicit HxCell(const HxVal& v) : HxObjHeader(HX_CELL), val(v) { hx_retain_val(val); }
    ~HxCell() override { hx_release_val(val); }
};

struct HxTask : HxObjHeader {
    std::thread worker;
    std::mutex mtx;
    std::condition_variable cv;
    bool finished = false;
    bool joined = false;
    bool had_error = false;
    std::atomic<bool> cancelled{false};
    HxVal result = hx_nul();
    HxVal error = hx_nul();
    std::vector<HxVal> callbacks;

    HxTask() : HxObjHeader(HX_TACHE) {}
    ~HxTask() override {
        if (worker.joinable()) worker.join();
        hx_release_val(result);
        hx_release_val(error);
        for (auto& cb : callbacks) hx_release_val(cb);
    }
};

struct HxHandleObj : HxObjHeader {
    std::string type_tag;
    void* native_ptr = nullptr;
    HxHandleDestroyFn on_destroy = nullptr;
    HxHandleMethodFn on_method = nullptr;
    HxHandleAttrGetFn on_attr_get = nullptr;
    HxHandleAttrSetFn on_attr_set = nullptr;

    HxHandleObj(std::string tag, void* ptr, HxHandleDestroyFn d, HxHandleMethodFn m,
                HxHandleAttrGetFn ag, HxHandleAttrSetFn as)
        : HxObjHeader(HX_HANDLE), type_tag(std::move(tag)), native_ptr(ptr),
          on_destroy(d), on_method(m), on_attr_get(ag), on_attr_set(as) {}
    ~HxHandleObj() override {
        if (on_destroy && native_ptr) {
            on_destroy(native_ptr);
            native_ptr = nullptr;
        }
    }
};

struct HxMutexObj : HxObjHeader {
    std::mutex mtx;
    HxMutexObj() : HxObjHeader(HX_VERROU) {}
};

struct HxChannelObj : HxObjHeader {
    std::mutex mtx;
    std::condition_variable cv;
    std::condition_variable cv_not_full;
    std::deque<HxVal> queue;
    size_t capacity = 0; // 0 = unbounded async channel, >0 = bounded backpressure channel
    bool closed = false;

    explicit HxChannelObj(size_t cap = 0) : HxObjHeader(HX_CANAL), capacity(cap) {}
    ~HxChannelObj() override {
        for (auto& v : queue) hx_release_val(v);
    }
};

struct HxHttpServerObj : HxObjHeader {
    intptr_t listen_socket = -1;
    int port = 0;
    bool open = false;
    HxHttpServerObj() : HxObjHeader(HX_SERVEUR) {}
    ~HxHttpServerObj() override;
};

struct HxClassDef {
    std::string name;
    std::string parent;
    bool is_struct = false;
    std::vector<std::pair<std::string, HxVal>> field_defaults;
    std::unordered_map<std::string, HxVal> methods;

    ~HxClassDef() {
        for (auto& f : field_defaults) hx_release_val(f.second);
        for (auto& m : methods) hx_release_val(m.second);
    }
};

struct HxCallFrame {
    std::string func_name;
    std::string file_name;
    int64_t line = 0;
};

struct HxThreadCtx {
    std::vector<HxCallFrame> frames;
    HxVal active_exception = hx_nul();
    ~HxThreadCtx() { hx_release_val(active_exception); }
};

struct HxGlobalState {
    std::mutex mtx;
    std::vector<std::string> cli_args;
    std::vector<HxVal> globals;
    std::unordered_map<std::string, std::unique_ptr<HxClassDef>> classes;
    std::unordered_map<std::string, HxVal> stdlib_modules;
    std::string log_level = "INFO";
    std::string log_file;
    uint64_t rng_state = 0;
    std::atomic<int64_t> tasks_launched{0};
    std::atomic<int64_t> tasks_active{0};
    std::atomic<int64_t> tasks_completed{0};
    std::atomic<int64_t> tasks_cancelled{0};

    ~HxGlobalState() {
        for (auto& g : globals) hx_release_val(g);
        for (auto& kv : stdlib_modules) hx_release_val(kv.second);
    }
};

// --- Internal helpers shared across runtime translation units ---
inline HxVal hx_make_obj_val(HxObjHeader* o) {
    HxVal v{};
    v.kind = o->kind;
    v.flags = 1;
    v.as.obj = o;
    return v;
}

inline HxVal hx_str_new(const std::string& s) {
    return hx_make_obj_val(new HxString(s));
}

inline HxVal hx_native_fn_new(std::string name, std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> fn) {
    auto* cl = new HxClosure();
    cl->name = std::move(name);
    cl->native_fn = std::move(fn);
    return hx_make_obj_val(cl);
}

inline HxGlobalState* hx_gs(HxRuntimeAPI* rt) {
    return static_cast<HxGlobalState*>(rt->global_state);
}

inline HxThreadCtx* hx_tc(HxRuntimeAPI* rt) {
    return static_cast<HxThreadCtx*>(rt->thread_ctx);
}

std::string hx_val_to_string(const HxVal& v, bool repr = false);
bool hx_val_is_truthy(const HxVal& v);
bool hx_val_equals(const HxVal& a, const HxVal& b);
int hx_val_compare(HxRuntimeAPI* rt, const HxVal& a, const HxVal& b);
bool hx_val_as_number(const HxVal& v, double& out);
bool hx_val_as_int(const HxVal& v, int64_t& out);
std::string hx_type_name(const HxVal& v);
void hx_raise(HxRuntimeAPI* rt, const std::string& err_type, const std::string& msg);
std::string hx_format_traceback(HxRuntimeAPI* rt);

void hx_dict_set(HxDict* d, const HxVal& key, const HxVal& val);
bool hx_dict_get(const HxDict* d, const HxVal& key, HxVal& out);
bool hx_dict_del(HxDict* d, const HxVal& key);
bool hx_dict_has(const HxDict* d, const HxVal& key);

bool hx_set_add(HxSet* s, const HxVal& v);
bool hx_set_has(const HxSet* s, const HxVal& v);
bool hx_set_del(HxSet* s, const HxVal& v);

// Kwargs-aware argument helpers (used by stdlib, Qt6, and extensions)
int64_t hx_arg_pos_count(const HxVal* args, int64_t argc);
bool    hx_arg_get(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, HxVal& out);
std::string hx_arg_str(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, const std::string& def = "");
int64_t hx_arg_int(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, int64_t def = 0);
double  hx_arg_num(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, double def = 0.0);
bool    hx_arg_bool(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, bool def = false);

// Host API for dynamic extension DLLs (e.g. hexal_qt6.dll)
const HxHostAPI* hx_get_host_api();
bool hx_try_load_extension_module(HxRuntimeAPI* rt, const std::string& mod_name, HxVal& out_mod);
void hx_extensions_shutdown();

// Stdlib module builders
HxVal hx_build_mod_math(HxRuntimeAPI* rt);
HxVal hx_build_mod_texte(HxRuntimeAPI* rt);
HxVal hx_build_mod_fichiers(HxRuntimeAPI* rt);
HxVal hx_build_mod_systeme(HxRuntimeAPI* rt);
HxVal hx_build_mod_journal(HxRuntimeAPI* rt);
HxVal hx_build_mod_tests(HxRuntimeAPI* rt);

HxVal hx_build_mod_reseau(HxRuntimeAPI* rt);
HxVal hx_build_mod_json(HxRuntimeAPI* rt);
HxVal hx_build_mod_regex(HxRuntimeAPI* rt);
HxVal hx_build_mod_crypto(HxRuntimeAPI* rt);
HxVal hx_build_mod_compression(HxRuntimeAPI* rt);
HxVal hx_build_mod_concurrence(HxRuntimeAPI* rt);

// New HEXAL 2.0.0 core native modules (non-Qt / OS fallback)
HxVal hx_build_mod_temps(HxRuntimeAPI* rt);
HxVal hx_build_mod_processus(HxRuntimeAPI* rt);
HxVal hx_build_mod_ffi(HxRuntimeAPI* rt);
HxVal hx_build_mod_presse_papiers_fallback(HxRuntimeAPI* rt);
HxVal hx_build_mod_audio_fallback(HxRuntimeAPI* rt);

// Shared internal crypto/JSON/HTTP helpers reused across runtime modules (auth, serveur, ia, CLI)
HxVal hx_json_parse_string(HxRuntimeAPI* rt, const std::string& s);
std::string hx_json_stringify(const HxVal& v, bool pretty = false);
std::vector<uint8_t> hx_sha256_bytes(const uint8_t* data, size_t len);
std::string hx_sha256_hex(const uint8_t* data, size_t len);
std::vector<uint8_t> hx_hmac_sha256_bytes(const std::string& key, const std::string& msg);
bool hx_fill_csprng(uint8_t* dst, size_t n);
void hx_http_request_ext(HxRuntimeAPI* rt, const std::string& method, const std::string& url,
                         const std::string& body, const HxVal* headersVal,
                         int timeoutMs, int retries, bool raiseOnNetErr, HxVal* out);

// New HEXAL 3.0.0 standard modules (API REST, Auth/JWT/OAuth2, XML, IA)
HxVal hx_build_mod_serveur(HxRuntimeAPI* rt);
HxVal hx_build_mod_auth(HxRuntimeAPI* rt);
HxVal hx_build_mod_xml(HxRuntimeAPI* rt);
HxVal hx_build_mod_ia(HxRuntimeAPI* rt);

// New HEXAL 3.1.0 standard modules (Événements, Configuration typée, Sérialisation avancée)
HxVal hx_build_mod_evenements(HxRuntimeAPI* rt);
HxVal hx_build_mod_configuration(HxRuntimeAPI* rt);
HxVal hx_build_mod_serialisation(HxRuntimeAPI* rt);
uint32_t hx_crc32_bytes(const uint8_t* data, size_t len);

// Builtin method dispatch for strings, lists, dicts, sets, tuples, errors
bool hx_dispatch_builtin_method(HxRuntimeAPI* rt, const HxVal* obj, const char* name,
                                const HxVal* args, int64_t argc, HxVal* out);
