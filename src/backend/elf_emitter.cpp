#include "backend/elf_emitter.hpp"

#include <cstring>
#include <fstream>

namespace hexal {

namespace {
void putU16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}
void putU32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFF));
}
void putU64(std::vector<uint8_t>& v, uint64_t x) {
    for (int i = 0; i < 8; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFF));
}
size_t alignUp64(size_t v, size_t a) { return (v + a - 1) & ~(a - 1); }
} // namespace

std::vector<uint8_t> ElfEmitter::construireELF64(const CompiledNativeUnit& unit) {
    // Build a valid ELF64 x86-64 executable layout with PT_LOAD segments for .hxtext (RX) and .hxdata (R)
    // plus full Section Header Table (.shstrtab, .hxtext, .hxdata) so readelf/objdump can inspect it cleanly.
    const uint64_t baseVaddr = 0x400000ULL;
    const size_t ehdrSize = 64;
    const size_t phdrSize = 56;
    const size_t numPhdrs = 2;

    std::vector<uint8_t> code = unit.code;
    if (code.empty()) code.push_back(0xC3);
    std::vector<uint8_t> rodata = unit.rodata;
    if (rodata.empty()) rodata.push_back(0);

    size_t codeFileOff = 0x1000;
    uint64_t codeVaddr = baseVaddr + codeFileOff;
    size_t rodataFileOff = alignUp64(codeFileOff + code.size(), 0x1000);
    uint64_t rodataVaddr = baseVaddr + rodataFileOff;

    // Resolve RIP-relative relocations from .hxtext -> .hxdata
    for (const auto& rel : unit.relocs) {
        if (rel.kind == RelocKind::CodeToRodataRel32 && rel.codeOffset + 4 <= code.size()) {
            int64_t target = static_cast<int64_t>(rodataVaddr + rel.targetIndex);
            int64_t nextRip = static_cast<int64_t>(codeVaddr + rel.codeOffset + 4);
            uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(target - nextRip));
            code[rel.codeOffset + 0] = static_cast<uint8_t>(u & 0xFF);
            code[rel.codeOffset + 1] = static_cast<uint8_t>((u >> 8) & 0xFF);
            code[rel.codeOffset + 2] = static_cast<uint8_t>((u >> 16) & 0xFF);
            code[rel.codeOffset + 3] = static_cast<uint8_t>((u >> 24) & 0xFF);
        }
    }

    const std::string shstrtab = std::string("\0.hxtext\0.hxdata\0.shstrtab\0", 27);
    size_t shstrOff = alignUp64(rodataFileOff + rodata.size(), 16);
    size_t shdrOff = alignUp64(shstrOff + shstrtab.size(), 16);

    std::vector<uint8_t> elf;
    // ELF64 Header (64 bytes)
    elf.insert(elf.end(), {0x7F, 'E', 'L', 'F', 2, 1, 1, 0, 0,0,0,0,0,0,0,0}); // e_ident
    putU16(elf, 2);                           // e_type = ET_EXEC
    putU16(elf, 62);                          // e_machine = EM_X86_64
    putU32(elf, 1);                           // e_version
    putU64(elf, codeVaddr + unit.entryOffset);// e_entry
    putU64(elf, ehdrSize);                    // e_phoff
    putU64(elf, shdrOff);                     // e_shoff
    putU32(elf, 0);                           // e_flags
    putU16(elf, ehdrSize);                    // e_ehsize
    putU16(elf, phdrSize);                    // e_phentsize
    putU16(elf, numPhdrs);                    // e_phnum
    putU16(elf, 64);                          // e_shentsize
    putU16(elf, 4);                           // e_shnum (NULL, .hxtext, .hxdata, .shstrtab)
    putU16(elf, 3);                           // e_shstrndx

    // Program Header 0: .hxtext (PT_LOAD, PF_R | PF_X)
    putU32(elf, 1);                           // PT_LOAD
    putU32(elf, 5);                           // PF_R | PF_X
    putU64(elf, codeFileOff);
    putU64(elf, codeVaddr);
    putU64(elf, codeVaddr);
    putU64(elf, code.size());
    putU64(elf, code.size());
    putU64(elf, 0x1000);

    // Program Header 1: .hxdata (PT_LOAD, PF_R)
    putU32(elf, 1);                           // PT_LOAD
    putU32(elf, 4);                           // PF_R
    putU64(elf, rodataFileOff);
    putU64(elf, rodataVaddr);
    putU64(elf, rodataVaddr);
    putU64(elf, rodata.size());
    putU64(elf, rodata.size());
    putU64(elf, 0x1000);

    elf.resize(codeFileOff, 0);
    elf.insert(elf.end(), code.begin(), code.end());
    elf.resize(rodataFileOff, 0);
    elf.insert(elf.end(), rodata.begin(), rodata.end());
    elf.resize(shstrOff, 0);
    elf.insert(elf.end(), shstrtab.begin(), shstrtab.end());
    elf.resize(shdrOff, 0);

    auto writeShdr = [&](uint32_t name, uint32_t type, uint64_t flags, uint64_t addr,
                         uint64_t off, uint64_t sz, uint64_t align) {
        putU32(elf, name); putU32(elf, type); putU64(elf, flags); putU64(elf, addr);
        putU64(elf, off); putU64(elf, sz); putU32(elf, 0); putU32(elf, 0);
        putU64(elf, align); putU64(elf, 0);
    };
    writeShdr(0,  0, 0, 0, 0, 0, 0);                                   // SHT_NULL
    writeShdr(1,  1, 6, codeVaddr, codeFileOff, code.size(), 16);      // .hxtext (ALLOC|EXECINSTR)
    writeShdr(9,  1, 2, rodataVaddr, rodataFileOff, rodata.size(), 16);// .hxdata (ALLOC)
    writeShdr(17, 3, 0, 0, shstrOff, shstrtab.size(), 1);              // .shstrtab (SHT_STRTAB)

    return elf;
}

bool ElfEmitter::emettreELF64(const CompiledNativeUnit& unit,
                              const std::filesystem::path& outputPath,
                              std::string& erreur) {
    auto bytes = construireELF64(unit);
    if (outputPath.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(outputPath.parent_path(), ec);
    }
    std::ofstream f(outputPath, std::ios::binary | std::ios::trunc);
    if (!f) { erreur = "Impossible d'écrire l'image ELF64 : " + outputPath.string(); return false; }
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(f);
}

} // namespace hexal
