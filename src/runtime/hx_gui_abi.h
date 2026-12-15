#pragma once

#include "runtime/hx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// HEXAL 2.0.0 Pluggable Extension & Graphics Backend C ABI
// Allows hexal_qt6.dll (Qt 6 Widgets + Qt Quick/QML) or any future backend
// (GTK4, SDL3, custom native plugins) to extend HEXAL without modifying the compiler.
// ============================================================================

#define HX_EXT_ABI_VERSION 200
#define HX_EXT_WIDGET_MAGIC 0x48583344u

// Shared C-ABI header placed at offset 0 of external Qt widget handle payloads
// (e.g. `Scene3D` / `Viewport3D` in hexal_3d.dll) so `interface` layouts in
// hexal_qt6.dll can embed them natively without cross-DLL RTTI coupling.
typedef struct HxExternalWidgetHeader {
    uint32_t magic;
    void* qwidget_ptr;
} HxExternalWidgetHeader;

typedef struct HxHandleObj HxHandleObj;

typedef void (*HxHandleDestroyFn)(void* native_ptr);
typedef int  (*HxHandleMethodFn)(HxRuntimeAPI* rt, void* native_ptr, const char* type_tag,
                                 const char* method, const HxVal* args, int64_t argc, HxVal* out);
typedef int  (*HxHandleAttrGetFn)(HxRuntimeAPI* rt, void* native_ptr, const char* type_tag,
                                  const char* attr, HxVal* out);
typedef int  (*HxHandleAttrSetFn)(HxRuntimeAPI* rt, void* native_ptr, const char* type_tag,
                                  const char* attr, const HxVal* val);

typedef void (*HxExtModuleFn)(HxRuntimeAPI* rt, const HxVal* args, int64_t argc, HxVal* out);

// Host services passed by hexal_rt into an extension DLL's entry point.
typedef struct HxHostAPI {
    uint32_t abi_version;
    uint32_t reserved;

    // Value creation & inspection helpers
    void (*make_str)(const char* utf8, int64_t len, HxVal* out);
    void (*make_list)(const HxVal* elems, int64_t count, HxVal* out);
    void (*make_dict)(const HxVal* pairs, int64_t pair_count, HxVal* out);
    void (*make_handle)(const char* type_tag, void* native_ptr,
                        HxHandleDestroyFn on_destroy,
                        HxHandleMethodFn on_method,
                        HxHandleAttrGetFn on_attr_get,
                        HxHandleAttrSetFn on_attr_set,
                        HxVal* out);
    void* (*get_handle_ptr)(const HxVal* v, const char* expected_tag);
    const char* (*get_handle_tag)(const HxVal* v);

    // String/value helpers (returns pointer valid while HxVal is alive, or writes into buf)
    const char* (*get_str_cstr)(const HxVal* v, int64_t* out_len);
    void (*val_to_str)(const HxVal* v, HxVal* out_str);
    int64_t (*val_to_bool)(const HxVal* v);
    int64_t (*val_to_int)(const HxVal* v, int64_t* out);
    int64_t (*val_to_double)(const HxVal* v, double* out);
    int64_t (*list_len)(const HxVal* v);
    int64_t (*list_get)(const HxVal* v, int64_t idx, HxVal* out);
    void    (*list_push)(const HxVal* v, const HxVal* item);
    int64_t (*dict_len)(const HxVal* v);
    int64_t (*dict_entry)(const HxVal* v, int64_t idx, HxVal* out_k, HxVal* out_v);
    int64_t (*dict_get_str)(const HxVal* v, const char* key, HxVal* out);
    void    (*dict_set_str)(const HxVal* v, const char* key, const HxVal* val);

    // Kwargs-aware argument resolution (supports positional AND named arguments!)
    int64_t (*arg_pos_count)(const HxVal* args, int64_t argc);
    int64_t (*arg_get)(const HxVal* args, int64_t argc, int64_t pos_idx, const char* kw_name, HxVal* out);

    // Lifecycle & exception raising
    void (*retain)(const HxVal* v);
    void (*release)(HxVal* v);
    void (*assign_out)(HxVal* out, HxVal v); // takes ownership of v
    void (*raise_error)(HxRuntimeAPI* rt, const char* err_type, const char* msg);

    // Invoke any HEXAL closure/function callback safely
    void (*call_callback)(HxRuntimeAPI* rt, const HxVal* fn_val, const HxVal* args, int64_t argc, HxVal* out);

    // Module builder helpers for extension registration
    void (*make_module_obj)(const char* mod_name, HxVal* out_mod);
    void (*module_add_fn)(const HxVal* mod, const char* fn_name, HxExtModuleFn fn);
    void (*module_add_val)(const HxVal* mod, const char* val_name, const HxVal* val);
} HxHostAPI;

// Signature exported by `hexal_qt6.dll` (and any HEXAL 2.0 native extension DLL):
//   extern "C" __declspec(dllexport) int hx_extension_get_module(
//       const HxHostAPI* host, HxRuntimeAPI* rt, const char* mod_name, HxVal* out_mod);
typedef int (*HxExtGetModuleFn)(const HxHostAPI* host, HxRuntimeAPI* rt, const char* mod_name, HxVal* out_mod);

#ifdef __cplusplus
}
#endif
