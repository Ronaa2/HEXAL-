#include "backend/macho_emitter.hpp"

#include <cstring>
#include <fstream>

namespace hexal {

namespace {
void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFF));
}
void put64(std::vector<uint8_t>& v, uint64_t x) {
    for (int i = 0; i < 8; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFF));
}
void putFixedStr16(std::vector<uint8_t>& v, const char* s) {
    char buf[16]{};
    std::strncpy(buf, s, 16);
    v.insert(v.end(), buf, buf + 16);
}
size_t alignUp(size_t v, size_t a) { return (v + a - 1) & ~(a - 1); }
} // namespace

std::vector<uint8_t> MachOEmitter::construireMachO64(const CompiledNativeUnit& unit) {
    std::vector<uint8_t> code = unit.code;
    if (code.empty()) code.push_back(0xC3);
    std::vector<uint8_t> rodata = unit.rodata;
    if (rodata.empty()) rodata.push_back(0);

    const uint64_t baseVm = 0x100000000ULL;
    const uint32_t textSegCmdSize = 72 + 80; // segment_command_64 + 1 section_64
    const uint32_t dataSegCmdSize = 72 + 80;
    const uint32_t loadCmdsSize = textSegCmdSize + dataSegCmdSize;

    const size_t codeOff = 0x1000;
    const uint64_t codeVm = baseVm + codeOff;
    const size_t dataOff = alignUp(codeOff + code.size(), 0x1000);
    const uint64_t dataVm = baseVm + dataOff;

    for (const auto& rel : unit.relocs) {
        if (rel.kind == RelocKind::CodeToRodataRel32 && rel.codeOffset + 4 <= code.size()) {
            int64_t target = static_cast<int64_t>(dataVm + rel.targetIndex);
            int64_t nextRip = static_cast<int64_t>(codeVm + rel.codeOffset + 4);
            uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(target - nextRip));
            code[rel.codeOffset + 0] = static_cast<uint8_t>(u & 0xFF);
            code[rel.codeOffset + 1] = static_cast<uint8_t>((u >> 8) & 0xFF);
            code[rel.codeOffset + 2] = static_cast<uint8_t>((u >> 16) & 0xFF);
            code[rel.codeOffset + 3] = static_cast<uint8_t>((u >> 24) & 0xFF);
        }
    }

    std::vector<uint8_t> m;
    // mach_header_64 (32 bytes)
    put32(m, 0xFEEDFACFu);  // MH_MAGIC_64
    put32(m, 0x01000007u);  // CPU_TYPE_X86_64
    put32(m, 3);            // CPU_SUBTYPE_X86_64_ALL
    put32(m, 2);            // MH_EXECUTE
    put32(m, 2);            // ncmds
    put32(m, loadCmdsSize); // sizeofcmds
    put32(m, 0x00200000u);  // MH_PIE
    put32(m, 0);            // reserved

    // LC_SEGMENT_64 __TEXT + __hxtext
    put32(m, 0x19); // LC_SEGMENT_64
    put32(m, textSegCmdSize);
    putFixedStr16(m, "__TEXT");
    put64(m, baseVm);
    put64(m, dataOff); // vmsize
    put64(m, 0);       // fileoff
    put64(m, dataOff); // filesize
    put32(m, 5);       // maxprot RX
    put32(m, 5);       // initprot RX
    put32(m, 1);       // nsects
    put32(m, 0);       // flags

    putFixedStr16(m, "__hxtext");
    putFixedStr16(m, "__TEXT");
    put64(m, codeVm);
    put64(m, code.size());
    put32(m, static_cast<uint32_t>(codeOff));
    put32(m, 4);           // align 2^4 = 16
    put32(m, 0); put32(m, 0);
    put32(m, 0x80000400u); // S_ATTR_PURE_INSTRUCTIONS | S_ATTR_SOME_INSTRUCTIONS
    put32(m, 0); put32(m, 0); put32(m, 0);

    // LC_SEGMENT_64 __DATA_CONST + __hxdata
    size_t dataSegSz = alignUp(rodata.size(), 0x1000);
    put32(m, 0x19);
    put32(m, dataSegCmdSize);
    putFixedStr16(m, "__DATA_CONST");
    put64(m, dataVm);
    put64(m, dataSegSz);
    put64(m, dataOff);
    put64(m, dataSegSz);
    put32(m, 1); // maxprot R
    put32(m, 1); // initprot R
    put32(m, 1); // nsects
    put32(m, 0);

    putFixedStr16(m, "__hxdata");
    putFixedStr16(m, "__DATA_CONST");
    put64(m, dataVm);
    put64(m, rodata.size());
    put32(m, static_cast<uint32_t>(dataOff));
    put32(m, 4);
    put32(m, 0); put32(m, 0);
    put32(m, 0);
    put32(m, 0); put32(m, 0); put32(m, 0);

    m.resize(codeOff, 0);
    m.insert(m.end(), code.begin(), code.end());
    m.resize(dataOff, 0);
    m.insert(m.end(), rodata.begin(), rodata.end());
    m.resize(dataOff + dataSegSz, 0);
    return m;
}

bool MachOEmitter::emettreMachO64(const CompiledNativeUnit& unit,
                                  const std::filesystem::path& outputPath,
                                  std::string& erreur) {
    auto bytes = construireMachO64(unit);
    if (outputPath.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(outputPath.parent_path(), ec);
    }
    std::ofstream f(outputPath, std::ios::binary | std::ios::trunc);
    if (!f) { erreur = "Impossible d'écrire l'image Mach-O 64 : " + outputPath.string(); return false; }
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(f);
}

} // namespace hexal
