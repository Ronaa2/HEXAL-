#pragma once

#include "backend/x86_64_codegen.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hexal {

struct PeLinkOptions {
    bool debugMode = false;
};

struct PeLinkResult {
    bool ok = false;
    std::string erreur;
    uint32_t codeRva = 0;
    uint32_t rodataRva = 0;
    uint32_t entryRva = 0;
    size_t outputBytes = 0;
};

// Native HEXAL PE32+ Linker: links freshly compiled x86-64 machine code (.hxtext)
// and read-only data (.hxdata) with the embedded HEXAL runtime base into a standalone
// Windows PE32+ x86-64 executable without calling any external compiler or linker.
class PeLinker {
public:
    static PeLinkResult lierWindowsPE(const CompiledNativeUnit& unit,
                                      const std::filesystem::path& outputExe,
                                      const PeLinkOptions& opts = {});

    // Links against a provided runtime PE image buffer (useful for testing).
    static PeLinkResult lierDepuisImage(const uint8_t* basePe, size_t basePeSize,
                                        const CompiledNativeUnit& unit,
                                        std::vector<uint8_t>& outPe,
                                        const PeLinkOptions& opts = {});
};

} // namespace hexal
