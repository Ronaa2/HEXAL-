#pragma once

#include "backend/x86_64_codegen.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace hexal {

// Emits a valid macOS Mach-O 64-bit x86-64 binary image containing __TEXT,__hxtext
// and __DATA_CONST,__hxdata with System V AMD64 ABI machine code.
class MachOEmitter {
public:
    static bool emettreMachO64(const CompiledNativeUnit& unit,
                               const std::filesystem::path& outputPath,
                               std::string& erreur);
    static std::vector<uint8_t> construireMachO64(const CompiledNativeUnit& unit);
};

} // namespace hexal
