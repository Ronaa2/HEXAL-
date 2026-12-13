#pragma once

#include "backend/x86_64_codegen.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace hexal {

// Emits a valid Linux ELF64 x86-64 object/image containing the compiled .hxtext and .hxdata sections
// with System V AMD64 ABI machine code and resolved RIP-relative relocations.
class ElfEmitter {
public:
    static bool emettreELF64(const CompiledNativeUnit& unit,
                             const std::filesystem::path& outputPath,
                             std::string& erreur);
    static std::vector<uint8_t> construireELF64(const CompiledNativeUnit& unit);
};

} // namespace hexal
