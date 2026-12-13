#pragma once

#include "backend/x86_64_asm.hpp"
#include "ir/ir.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace hexal {

enum class TargetABI {
    WindowsX64,
    SysV_AMD64
};

struct CompiledNativeUnit {
    std::vector<uint8_t> code;       // .hxtext machine code
    std::vector<uint8_t> rodata;     // .hxdata NUL-terminated UTF-8 strings & constants
    std::vector<size_t> funcOffsets; // byte offset of each IRFunc in .hxtext
    std::vector<MachineReloc> relocs;
    size_t entryOffset = 0;
    uint64_t globalCount = 0;
    std::string asmListing;          // populated if emitAsm == true
};

class X86_64CodeGen {
public:
    explicit X86_64CodeGen(TargetABI abi = TargetABI::WindowsX64, bool emitAsm = false);

    CompiledNativeUnit compiler(const IRModule& mod);

private:
    TargetABI abi_;
    bool emitAsm_;
    X86_64Assembler a_;
    std::vector<uint8_t> rodata_;
    std::vector<size_t> stringOffsets_;
    std::vector<size_t> funcOffsets_;

    size_t addRodataString(const std::string& s);
    int32_t slotDisp(int reg) const { return -(48 + 16 * (reg + 1)); }

    void compileFunction(const IRModule& mod, size_t funcIdx);
    void emitReleaseIfHeap(int32_t disp);
    void emitStoreImmVal(int32_t disp, uint32_t kind, uint64_t payload);
    void emitCopyArgListToBuf(const std::vector<int>& regs, int32_t argBufDisp);
    void emitCallRT(size_t rtOffset);
    void emitCheckExc(int excLabel);

    // ABI argument register helpers (arg indices 0..6)
    void setCallArgReg(int idx, Reg64 src);
    void setCallArgImm(int idx, int64_t imm);
    void setCallArgLea(int idx, Reg64 base, int32_t disp);
    void setCallArgRodata(int idx, size_t rodataOff);
    void setCallArgFunc(int idx, size_t funcIdx);
};

} // namespace hexal
