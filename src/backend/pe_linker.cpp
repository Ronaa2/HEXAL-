#include "backend/pe_linker.hpp"
#include "runtime/hx_runtime.h"

#include <algorithm>
#include <cstring>
#include <fstream>

// Embedded compiled hexal_rt_base.exe produced during HEXAL compiler build.
extern const uint8_t HX_RT_BASE_PE[];
extern const size_t  HX_RT_BASE_PE_SIZE;

namespace hexal {

namespace {

static uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
    uint16_t v = 0;
    std::memcpy(&v, b.data() + off, 2);
    return v;
}
static uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
    uint32_t v = 0;
    std::memcpy(&v, b.data() + off, 4);
    return v;
}
static void writeU16(std::vector<uint8_t>& b, size_t off, uint16_t v) {
    std::memcpy(b.data() + off, &v, 2);
}
static void writeU32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    std::memcpy(b.data() + off, &v, 4);
}

static uint32_t alignUp(uint32_t val, uint32_t align) {
    if (align == 0) return val;
    return (val + align - 1) & ~(align - 1);
}

static uint32_t computePeChecksum(const std::vector<uint8_t>& img, size_t checksumFieldOff) {
    uint64_t sum = 0;
    size_t n = img.size();
    for (size_t i = 0; i + 1 < n; i += 2) {
        if (i == checksumFieldOff || i == checksumFieldOff + 2) continue;
        uint16_t word = static_cast<uint16_t>(img[i] | (static_cast<uint16_t>(img[i + 1]) << 8));
        sum += word;
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    if (n & 1) {
        sum += img[n - 1];
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    sum = (sum & 0xFFFF) + (sum >> 16);
    return static_cast<uint32_t>(sum + n);
}

} // namespace

PeLinkResult PeLinker::lierDepuisImage(const uint8_t* basePe, size_t basePeSize,
                                       const CompiledNativeUnit& unit,
                                       std::vector<uint8_t>& outPe,
                                       const PeLinkOptions& opts) {
    PeLinkResult res;
    if (!basePe || basePeSize < 256) {
        res.erreur = "Image runtime PE de base invalide ou vide.";
        return res;
    }

    outPe.assign(basePe, basePe + basePeSize);

    // 1. Validate MZ & PE\0\0 headers
    if (outPe[0] != 'M' || outPe[1] != 'Z') {
        res.erreur = "En-tête DOS (MZ) invalide dans l'image runtime.";
        return res;
    }
    uint32_t peOff = readU32(outPe, 0x3C);
    if (peOff + 24 + 240 > outPe.size() || std::memcmp(outPe.data() + peOff, "PE\0\0", 4) != 0) {
        res.erreur = "Signature PE\\0\\0 invalide dans l'image runtime.";
        return res;
    }

    size_t coffOff = peOff + 4;
    uint16_t numSections = readU16(outPe, coffOff + 2);
    uint16_t optHdrSize = readU16(outPe, coffOff + 16);
    size_t optOff = coffOff + 20;

    uint16_t optMagic = readU16(outPe, optOff);
    if (optMagic != 0x020B) {
        res.erreur = "L'image runtime n'est pas au format PE32+ (x86-64).";
        return res;
    }

    uint32_t sectionAlign = readU32(outPe, optOff + 32);
    uint32_t fileAlign = readU32(outPe, optOff + 36);
    uint32_t sizeOfHeaders = readU32(outPe, optOff + 60);
    size_t secTableOff = optOff + optHdrSize;

    // 2. Ensure room in PE headers for 2 new section headers (.hxtext and .hxdata = 80 bytes)
    size_t secTableEnd = secTableOff + static_cast<size_t>(numSections) * 40;
    uint32_t minRawPtr = UINT32_MAX;
    for (uint16_t i = 0; i < numSections; ++i) {
        uint32_t rawPtr = readU32(outPe, secTableOff + i * 40 + 20);
        if (rawPtr > 0 && rawPtr < minRawPtr) minRawPtr = rawPtr;
    }
    if (secTableEnd + 80 > minRawPtr) {
        // Shift all section raw data forward by one FileAlignment block
        uint32_t shift = fileAlign;
        outPe.insert(outPe.begin() + minRawPtr, shift, 0);
        sizeOfHeaders = alignUp(sizeOfHeaders + shift, fileAlign);
        writeU32(outPe, optOff + 60, sizeOfHeaders);
        for (uint16_t i = 0; i < numSections; ++i) {
            size_t sh = secTableOff + i * 40;
            uint32_t rawPtr = readU32(outPe, sh + 20);
            if (rawPtr > 0) writeU32(outPe, sh + 20, rawPtr + shift);
        }
    }

    // 3. Clear Debug & Security data directories so generated .exe is clean
    uint32_t numDataDirs = readU32(outPe, optOff + 108);
    size_t dataDirBase = optOff + 112;
    if (numDataDirs > 4) { // Certificate table
        writeU32(outPe, dataDirBase + 4 * 8, 0);
        writeU32(outPe, dataDirBase + 4 * 8 + 4, 0);
    }
    if (numDataDirs > 6) { // Debug directory
        writeU32(outPe, dataDirBase + 6 * 8, 0);
        writeU32(outPe, dataDirBase + 6 * 8 + 4, 0);
    }

    // 4. Compute highest virtual address & highest file offset across existing sections
    uint32_t maxVirtEnd = sizeOfHeaders;
    uint32_t maxRawEnd = sizeOfHeaders;
    for (uint16_t i = 0; i < numSections; ++i) {
        size_t sh = secTableOff + i * 40;
        uint32_t vSize = readU32(outPe, sh + 8);
        uint32_t vAddr = readU32(outPe, sh + 12);
        uint32_t rSize = readU32(outPe, sh + 16);
        uint32_t rPtr  = readU32(outPe, sh + 20);
        maxVirtEnd = std::max(maxVirtEnd, vAddr + std::max(vSize, rSize));
        if (rPtr > 0) maxRawEnd = std::max(maxRawEnd, rPtr + rSize);
    }
    if (outPe.size() < maxRawEnd) outPe.resize(maxRawEnd, 0);
    // Pad file end to FileAlignment
    uint32_t codeRawPtr = alignUp(static_cast<uint32_t>(outPe.size()), fileAlign);
    outPe.resize(codeRawPtr, 0);

    // 5. Assign RVAs for .hxtext and .hxdata
    std::vector<uint8_t> codeSec = unit.code;
    if (codeSec.empty()) codeSec.push_back(0xC3); // ret
    std::vector<uint8_t> rodataSec = unit.rodata;
    if (rodataSec.empty()) rodataSec.push_back(0);

    uint32_t codeVirtSize = static_cast<uint32_t>(codeSec.size());
    uint32_t codeRawSize = alignUp(codeVirtSize, fileAlign);
    uint32_t codeRva = alignUp(maxVirtEnd, sectionAlign);

    uint32_t rodataVirtSize = static_cast<uint32_t>(rodataSec.size());
    uint32_t rodataRawSize = alignUp(rodataVirtSize, fileAlign);
    uint32_t rodataRva = alignUp(codeRva + std::max(codeVirtSize, codeRawSize), sectionAlign);
    uint32_t rodataRawPtr = codeRawPtr + codeRawSize;

    // 6. Resolve RIP-relative CodeToRodataRel32 relocations inside .hxtext
    for (const auto& rel : unit.relocs) {
        if (rel.kind == RelocKind::CodeToRodataRel32) {
            if (rel.codeOffset + 4 > codeSec.size()) {
                res.erreur = "Relocation hors limites dans .hxtext.";
                return res;
            }
            int64_t targetRva = static_cast<int64_t>(rodataRva) + static_cast<int64_t>(rel.targetIndex);
            int64_t nextRipRva = static_cast<int64_t>(codeRva) + static_cast<int64_t>(rel.codeOffset) + 4;
            int32_t disp = static_cast<int32_t>(targetRva - nextRipRva);
            uint32_t u = static_cast<uint32_t>(disp);
            codeSec[rel.codeOffset + 0] = static_cast<uint8_t>(u & 0xFF);
            codeSec[rel.codeOffset + 1] = static_cast<uint8_t>((u >> 8) & 0xFF);
            codeSec[rel.codeOffset + 2] = static_cast<uint8_t>((u >> 16) & 0xFF);
            codeSec[rel.codeOffset + 3] = static_cast<uint8_t>((u >> 24) & 0xFF);
        }
    }

    // 7. Locate HxEntryDescriptor by its 128-bit magic and patch it
    uint64_t magic[2] = { HX_ENTRY_MAGIC_1, HX_ENTRY_MAGIC_2 };
    size_t descPos = std::string::npos;
    for (size_t i = 0; i + sizeof(HxEntryDescriptor) <= outPe.size(); i += 4) {
        if (std::memcmp(outPe.data() + i, magic, 16) == 0) {
            descPos = i;
            break;
        }
    }
    if (descPos == std::string::npos) {
        res.erreur = "Descripteur d'entrée HEXAL (g_hx_entry_desc) introuvable dans l'image runtime.";
        return res;
    }

    HxEntryDescriptor desc{};
    desc.magic1 = HX_ENTRY_MAGIC_1;
    desc.magic2 = HX_ENTRY_MAGIC_2;
    desc.entry_rva = static_cast<uint64_t>(codeRva) + static_cast<uint64_t>(unit.entryOffset);
    desc.rodata_rva = static_cast<uint64_t>(rodataRva);
    desc.rodata_size = static_cast<uint64_t>(rodataSec.size());
    desc.global_count = unit.globalCount;
    desc.flags = opts.debugMode ? 1ULL : 0ULL;
    desc.reserved = 0;
    std::memcpy(outPe.data() + descPos, &desc, sizeof(desc));

    // 8. Append .hxtext and .hxdata section payloads
    outPe.insert(outPe.end(), codeSec.begin(), codeSec.end());
    outPe.resize(codeRawPtr + codeRawSize, 0);
    outPe.insert(outPe.end(), rodataSec.begin(), rodataSec.end());
    outPe.resize(rodataRawPtr + rodataRawSize, 0);

    // 9. Write the two new 40-byte IMAGE_SECTION_HEADER entries
    auto writeSectionHeader = [&](size_t shOff, const char* name, uint32_t vSize, uint32_t vAddr,
                                  uint32_t rSize, uint32_t rPtr, uint32_t chars) {
        std::memset(outPe.data() + shOff, 0, 40);
        std::memcpy(outPe.data() + shOff, name, std::min<size_t>(std::strlen(name), 8));
        writeU32(outPe, shOff + 8, vSize);
        writeU32(outPe, shOff + 12, vAddr);
        writeU32(outPe, shOff + 16, rSize);
        writeU32(outPe, shOff + 20, rPtr);
        writeU32(outPe, shOff + 36, chars);
    };

    writeSectionHeader(secTableEnd,      ".hxtext", codeVirtSize,   codeRva,   codeRawSize,   codeRawPtr,   0x60000020u);
    writeSectionHeader(secTableEnd + 40, ".hxdata", rodataVirtSize, rodataRva, rodataRawSize, rodataRawPtr, 0x40000040u);

    // 10. Update COFF & Optional Header fields + PE CheckSum
    writeU16(outPe, coffOff + 2, static_cast<uint16_t>(numSections + 2));
    uint32_t newSizeOfImage = alignUp(rodataRva + std::max(rodataVirtSize, rodataRawSize), sectionAlign);
    writeU32(outPe, optOff + 56, newSizeOfImage); // SizeOfImage
    writeU32(outPe, optOff + 4, readU32(outPe, optOff + 4) + codeRawSize);   // SizeOfCode
    writeU32(outPe, optOff + 8, readU32(outPe, optOff + 8) + rodataRawSize); // SizeOfInitializedData

    size_t checksumOff = optOff + 64;
    writeU32(outPe, checksumOff, 0);
    uint32_t chk = computePeChecksum(outPe, checksumOff);
    writeU32(outPe, checksumOff, chk);

    res.ok = true;
    res.codeRva = codeRva;
    res.rodataRva = rodataRva;
    res.entryRva = static_cast<uint32_t>(desc.entry_rva);
    res.outputBytes = outPe.size();
    return res;
}

PeLinkResult PeLinker::lierWindowsPE(const CompiledNativeUnit& unit,
                                     const std::filesystem::path& outputExe,
                                     const PeLinkOptions& opts) {
    std::vector<uint8_t> pe;
    PeLinkResult res = lierDepuisImage(HX_RT_BASE_PE, HX_RT_BASE_PE_SIZE, unit, pe, opts);
    if (!res.ok) return res;

    if (outputExe.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(outputExe.parent_path(), ec);
    }
    std::ofstream out(outputExe, std::ios::binary | std::ios::trunc);
    if (!out) {
        res.ok = false;
        res.erreur = "Impossible de créer l'exécutable : " + outputExe.string();
        return res;
    }
    out.write(reinterpret_cast<const char*>(pe.data()), static_cast<std::streamsize>(pe.size()));
    if (!out) {
        res.ok = false;
        res.erreur = "Erreur lors de l'écriture de : " + outputExe.string();
        return res;
    }
    return res;
}

} // namespace hexal
