#pragma once

#include <cstddef>
#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// HEXAL 1.0.0 Native Runtime ABI
// Shared by: hexal_rt, hexal_rt_base (PE stub), HEXAL IR VM, and x86-64 CodeGen.
// ============================================================================

typedef enum HxKind : uint32_t {
    HX_NUL      = 0,
    HX_BOOL     = 1,
    HX_ENTIER   = 2,   // int64_t
    HX_DECIMAL  = 3,   // double
    HX_TEXTE    = 4,   // HxString* (UTF-8, immutable, refcounted)
    HX_LISTE    = 5,   // HxList*
    HX_DICO     = 6,   // HxDict*
    HX_TUPLE    = 7,   // HxTuple*
    HX_ENSEMBLE = 8,   // HxSet*
    HX_OBJET    = 9,   // HxObject* (class/struct/module instance)
    HX_FONCTION = 10,  // HxClosure* (compiled x86-64 fn, VM fn, or native fn)
    HX_ENUM     = 11,  // HxEnumVal*
    HX_ERREUR   = 12,  // HxError*
    HX_CELL     = 13,  // HxCell* (mutable closure upvalue cell)
    HX_TACHE    = 14,  // HxTask* (OS thread handle)
    HX_VERROU   = 15,  // HxMutexObj*
    HX_CANAL    = 16,  // HxChannelObj*
    HX_SERVEUR  = 17,  // HxHttpServerObj*
    HX_KWARGS   = 18,  // HxDict* tagged as named-argument pack
    HX_HANDLE   = 19   // HxHandleObj* (Qt widgets, windows, images, DB, processes, FFI libs)
} HxKind;

struct HxObjHeader;
struct HxClosure;
struct HxRuntimeAPI;

typedef struct HxVal {
    uint32_t kind;
    uint32_t flags; // 0 = immediate value, 1 = heap refcounted object
    union {
        int64_t      i;
        double       f;
        uint64_t     bits;
        HxObjHeader* obj;
    } as;
} HxVal;

static_assert(sizeof(HxVal) == 16, "HxVal must be exactly 16 bytes");

// Standard ABI for every compiled HEXAL function (Windows x64 & System V AMD64).
// Also used for native runtime callbacks and VM-bridged closures.
typedef void (*HxCompiledFn)(
    HxRuntimeAPI* rt,
    const HxVal*  args,
    HxVal*        ret_out,
    HxClosure*    env,
    int64_t       argc
);

// Descriptor embedded inside hexal_rt_base's .hxdesc section and patched by pe_linker.
#define HX_ENTRY_MAGIC_1 0x54525F4C41584548ULL /* "HEXAL_RT" */
#define HX_ENTRY_MAGIC_2 0x313030305F584821ULL /* "!HX_0001" */

typedef struct HxEntryDescriptor {
    uint64_t magic1;
    uint64_t magic2;
    uint64_t entry_rva;      // RVA of compiled hexal_main in .hxtext
    uint64_t rodata_rva;     // RVA of .hxdata section
    uint64_t rodata_size;    // Size of .hxdata section
    uint64_t global_count;   // Number of global variable slots
    uint64_t flags;          // bit 0 = debug mode
    uint64_t reserved;
} HxEntryDescriptor;

// Per-thread runtime dispatch table passed in RCX (saved in RBX) to every HEXAL function.
typedef struct HxRuntimeAPI {
    // --- Hot header (fixed offsets used directly by x86-64 codegen) ---
    uint8_t        has_exception;   // offset 0: checked with `cmp byte ptr [rbx], 0`
    uint8_t        pad_[7];
    void*          thread_ctx;      // offset 8: per-thread call stack & active exception
    const uint8_t* rodata_base;     // offset 16: base of .hxdata
    void*          global_state;    // offset 24: process-wide runtime state

    // --- Memory management (ARC) ---
    void (*retain)(const HxVal* v);
    void (*release)(HxVal* v);
    void (*copy_val)(HxVal* dst, const HxVal* src);

    // --- Constructors ---
    void (*make_str)(HxRuntimeAPI* rt, const char* utf8, int64_t len, HxVal* out);
    void (*make_list)(HxRuntimeAPI* rt, const HxVal* elems, int64_t count, HxVal* out);
    void (*make_dict)(HxRuntimeAPI* rt, const HxVal* pairs, int64_t pair_count, HxVal* out);
    void (*make_kwargs)(HxRuntimeAPI* rt, const HxVal* pairs, int64_t pair_count, HxVal* out);
    void (*make_tuple)(HxRuntimeAPI* rt, const HxVal* elems, int64_t count, HxVal* out);
    void (*make_set)(HxRuntimeAPI* rt, const HxVal* elems, int64_t count, HxVal* out);
    void (*make_closure)(HxRuntimeAPI* rt, HxCompiledFn fn, const char* name, int64_t arity,
                         const HxVal* captures, int64_t cap_count, HxVal* out);
    void (*make_enum)(HxRuntimeAPI* rt, const char* enum_name, const char* variant_name,
                      const HxVal* payload, int64_t payload_count, HxVal* out);
    void (*make_object)(HxRuntimeAPI* rt, const char* class_name, HxVal* out);
    void (*make_error)(HxRuntimeAPI* rt, const char* err_type, const char* msg, HxVal* out);
    void (*make_cell)(HxRuntimeAPI* rt, const HxVal* init, HxVal* out);

    // --- Globals & Closures ---
    void (*global_get)(HxRuntimeAPI* rt, int64_t idx, HxVal* out);
    void (*global_set)(HxRuntimeAPI* rt, int64_t idx, const HxVal* val);
    void (*capture_get)(HxRuntimeAPI* rt, HxClosure* env, int64_t idx, HxVal* out);
    void (*capture_set)(HxRuntimeAPI* rt, HxClosure* env, int64_t idx, const HxVal* val);
    void (*cell_get)(HxRuntimeAPI* rt, const HxVal* cell, HxVal* out);
    void (*cell_set)(HxRuntimeAPI* rt, const HxVal* cell, const HxVal* val);

    // --- Arithmetic & Logic Operators ---
    void (*op_add)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_sub)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_mul)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_div)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_floordiv)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_mod)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_pow)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_neg)(HxRuntimeAPI* rt, const HxVal* a, HxVal* out);
    void (*op_not)(HxRuntimeAPI* rt, const HxVal* a, HxVal* out);

    // --- Comparisons & Membership ---
    void (*op_eq)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_neq)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_lt)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_le)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_gt)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_ge)(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out);
    void (*op_in)(HxRuntimeAPI* rt, const HxVal* elem, const HxVal* container, HxVal* out);

    // --- Unbox / Truthiness helpers ---
    int64_t (*to_bool)(HxRuntimeAPI* rt, const HxVal* v);
    int64_t (*to_i64)(HxRuntimeAPI* rt, const HxVal* v);
    double  (*to_f64)(HxRuntimeAPI* rt, const HxVal* v);

    // --- Collections, Indexing, Slicing, Iteration ---
    void    (*index_get)(HxRuntimeAPI* rt, const HxVal* target, const HxVal* idx, HxVal* out);
    void    (*index_set)(HxRuntimeAPI* rt, const HxVal* target, const HxVal* idx, const HxVal* val);
    void    (*slice_get)(HxRuntimeAPI* rt, const HxVal* target, const HxVal* start,
                         const HxVal* stop, const HxVal* step, HxVal* out);
    int64_t (*iter_begin)(HxRuntimeAPI* rt, const HxVal* iterable, HxVal* iter_out);
    void    (*iter_item)(HxRuntimeAPI* rt, const HxVal* iter_seq, int64_t idx, HxVal* out);

    // --- Attributes, Methods, Dynamic Calls ---
    void (*attr_get)(HxRuntimeAPI* rt, const HxVal* obj, const char* name, HxVal* out);
    void (*attr_set)(HxRuntimeAPI* rt, const HxVal* obj, const char* name, const HxVal* val);
    void (*method_call)(HxRuntimeAPI* rt, const HxVal* obj, const char* name,
                        const HxVal* args, int64_t argc, HxVal* out);
    void (*call_val)(HxRuntimeAPI* rt, const HxVal* callee, const HxVal* args,
                     int64_t argc, HxVal* out);

    // --- OOP Registration & Dispatch ---
    void    (*register_class)(HxRuntimeAPI* rt, const char* name, const char* parent_name, int64_t is_struct);
    void    (*register_method)(HxRuntimeAPI* rt, const char* class_name, const char* method_name, const HxVal* fn_val);
    void    (*register_field)(HxRuntimeAPI* rt, const char* class_name, const char* field_name, const HxVal* default_val);
    void    (*super_call)(HxRuntimeAPI* rt, const HxVal* self_obj, const char* cur_class,
                          const char* method_name, const HxVal* args, int64_t argc, HxVal* out);
    int64_t (*is_instance)(HxRuntimeAPI* rt, const HxVal* obj, const char* class_name);

    // --- Exceptions & Stack Frames ---
    void    (*frame_push)(HxRuntimeAPI* rt, const char* func_name, const char* file_name, int64_t line);
    void    (*frame_line)(HxRuntimeAPI* rt, int64_t line);
    void    (*frame_pop)(HxRuntimeAPI* rt);
    void    (*throw_val)(HxRuntimeAPI* rt, const HxVal* err_val);
    int64_t (*catch_check)(HxRuntimeAPI* rt, const char* err_type, HxVal* out_err);
    void    (*get_exc)(HxRuntimeAPI* rt, HxVal* out);
    void    (*clear_exc)(HxRuntimeAPI* rt);
    void    (*restore_exc)(HxRuntimeAPI* rt, const HxVal* err_val);

    // --- Builtins, Stdlib, String Formatting ---
    void (*builtin_call)(HxRuntimeAPI* rt, const char* name, const HxVal* args, int64_t argc, HxVal* out);
    void (*get_stdlib)(HxRuntimeAPI* rt, const char* mod_name, HxVal* out);
    void (*format_str)(HxRuntimeAPI* rt, const HxVal* parts, int64_t count, HxVal* out);
    void (*print_unhandled_exc)(HxRuntimeAPI* rt);
} HxRuntimeAPI;

// Lifecycle API called by hexal_rt_main or IR VM
void hx_runtime_init(HxRuntimeAPI* rt, int argc, char** argv, uint64_t global_count);
void hx_runtime_shutdown(HxRuntimeAPI* rt);

// Helper to create an immediate value
inline HxVal hx_nul() { HxVal v{}; v.kind = HX_NUL; v.flags = 0; v.as.bits = 0; return v; }
inline HxVal hx_bool(bool b) { HxVal v{}; v.kind = HX_BOOL; v.flags = 0; v.as.i = b ? 1 : 0; return v; }
inline HxVal hx_int(int64_t n) { HxVal v{}; v.kind = HX_ENTIER; v.flags = 0; v.as.i = n; return v; }
inline HxVal hx_float(double d) { HxVal v{}; v.kind = HX_DECIMAL; v.flags = 0; v.as.f = d; return v; }

#ifdef __cplusplus
}
#endif
