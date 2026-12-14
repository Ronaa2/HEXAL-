// ============================================================================
// HEXAL 1.0.0 Standalone Native Executable Runtime Entry Point
// This binary contains ONLY the HEXAL native runtime & standard library.
// It contains NO lexer, NO parser, NO AST, NO type checker, and NO interpreter.
// The HEXAL PE/ELF/Mach-O linker appends compiled x86-64 machine code (.hxtext)
// and constants (.hxdata) and patches g_hx_entry_desc with the entry RVA.
// ============================================================================

#include "runtime/hx_runtime.h"

#include <cstdint>
#include <iostream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if defined(_MSC_VER)
#pragma section(".hxdesc", read, write)
__declspec(allocate(".hxdesc"))
#elif defined(__APPLE__)
__attribute__((section("__DATA,__hxdesc"), used))
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((section(".hxdesc"), used))
#endif
volatile HxEntryDescriptor g_hx_entry_desc = {
    HX_ENTRY_MAGIC_1,
    HX_ENTRY_MAGIC_2,
    0, // entry_rva (patched by HEXAL native linker)
    0, // rodata_rva (patched by HEXAL native linker)
    0, // rodata_size
    0, // global_count
    0, // flags
    0  // reserved
};

#if defined(_MSC_VER)
__declspec(noinline)
#endif
static HxEntryDescriptor read_entry_desc() {
    HxEntryDescriptor d{};
    d.magic1 = g_hx_entry_desc.magic1;
    d.magic2 = g_hx_entry_desc.magic2;
    d.entry_rva = g_hx_entry_desc.entry_rva;
    d.rodata_rva = g_hx_entry_desc.rodata_rva;
    d.rodata_size = g_hx_entry_desc.rodata_size;
    d.global_count = g_hx_entry_desc.global_count;
    d.flags = g_hx_entry_desc.flags;
    return d;
}

int main(int argc, char** argv) {
    HxEntryDescriptor desc = read_entry_desc();
    if (desc.magic1 != HX_ENTRY_MAGIC_1 || desc.magic2 != HX_ENTRY_MAGIC_2 || desc.entry_rva == 0) {
        std::cerr << "Erreur runtime HEXAL : section de code natif (.hxtext) absente.\n";
        return 126;
    }

    HxRuntimeAPI rt{};
    hx_runtime_init(&rt, argc, argv, desc.global_count > 0 ? desc.global_count : 16);

#ifdef _WIN32
    uintptr_t imageBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
#else
    uintptr_t imageBase = 0;
#endif

    if (desc.rodata_rva != 0) {
        rt.rodata_base = reinterpret_cast<const uint8_t*>(imageBase + static_cast<uintptr_t>(desc.rodata_rva));
    }

    auto entryFn = reinterpret_cast<HxCompiledFn>(imageBase + static_cast<uintptr_t>(desc.entry_rva));
    HxVal ret = hx_nul();
    entryFn(&rt, nullptr, &ret, nullptr, 0);

    int exitCode = 0;
    if (rt.has_exception) {
        rt.print_unhandled_exc(&rt);
        exitCode = 1;
    }
    rt.release(&ret);
    hx_runtime_shutdown(&rt);
    return exitCode;
}
