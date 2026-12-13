#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hexal {

enum class Reg64 : uint8_t {
    RAX = 0, RCX = 1, RDX = 2, RBX = 3,
    RSP = 4, RBP = 5, RSI = 6, RDI = 7,
    R8  = 8, R9  = 9, R10 = 10, R11 = 11,
    R12 = 12, R13 = 13, R14 = 14, R15 = 15
};

enum class CondCode : uint8_t {
    E  = 0x4, // ==
    NE = 0x5, // !=
    L  = 0xC, // <
    GE = 0xD, // >=
    LE = 0xE, // <=
    G  = 0xF  // >
};

enum class RelocKind {
    CodeToCodeRel32,   // rel32 jump/call/lea to another function in .hxtext
    CodeToRodataRel32  // rip-relative disp32 to an offset in .hxdata
};

struct MachineReloc {
    size_t codeOffset = 0;   // byte offset of the 4-byte disp32 inside .hxtext
    RelocKind kind = RelocKind::CodeToRodataRel32;
    size_t targetIndex = 0;  // funcIdx (for CodeToCode) or byte offset in .hxdata (for CodeToRodata)
};

// Proprietary x86-64 machine code encoder with label fixups, RIP-relative relocations,
// and optional human-readable assembly trace (--emettre-asm).
class X86_64Assembler {
public:
    explicit X86_64Assembler(bool recordAsm = false) : recordAsm_(recordAsm) {}

    size_t pos() const { return code_.size(); }
    const std::vector<uint8_t>& bytes() const { return code_; }
    std::vector<uint8_t>& bytesMut() { return code_; }
    const std::vector<MachineReloc>& relocs() const { return relocs_; }
    const std::string& asmListing() const { return listing_; }

    int newLabel();
    void bindLabel(int id);
    void resolveLocalLabels();
    void note(const std::string& comment);

    // Core instructions
    void push(Reg64 r);
    void pop(Reg64 r);
    void ret();
    void nop();
    void cld();
    void repStosq();

    void mov(Reg64 dst, Reg64 src);
    void movImm64(Reg64 dst, uint64_t imm);
    void movImm32(Reg64 dst, uint32_t imm); // zero-extends to 64-bit
    void xorReg32(Reg64 dst, Reg64 src);

    void movLoad64(Reg64 dst, Reg64 base, int32_t disp);
    void movLoad32(Reg64 dst, Reg64 base, int32_t disp); // zero-extends to 64-bit
    void movStore64(Reg64 base, int32_t disp, Reg64 src);
    void movStore32(Reg64 base, int32_t disp, Reg64 src);
    void movStoreImm32(Reg64 base, int32_t disp, int32_t imm);    // dword ptr [base+disp], imm32
    void movStoreImm64Sext(Reg64 base, int32_t disp, int32_t imm);// qword ptr [base+disp], imm32

    void lea(Reg64 dst, Reg64 base, int32_t disp);
    void leaRodata(Reg64 dst, size_t rodataOffset);
    void leaFunc(Reg64 dst, size_t funcIdx);

    void addImm32(Reg64 dst, int32_t imm);
    void subImm32(Reg64 dst, int32_t imm);
    void add(Reg64 dst, Reg64 src);
    void sub(Reg64 dst, Reg64 src);
    void imul(Reg64 dst, Reg64 src);
    void neg(Reg64 r);

    void cmp(Reg64 a, Reg64 b);
    void cmpMem32Imm(Reg64 base, int32_t disp, int32_t imm);
    void cmpMem8Imm(Reg64 base, int32_t disp, uint8_t imm);
    void test(Reg64 a, Reg64 b);
    void setccAl(CondCode cc);
    void movzxEaxAl();

    void jmp(int labelId);
    void jcc(CondCode cc, int labelId);
    void callFunc(size_t funcIdx);
    void callMem(Reg64 base, int32_t disp);

private:
    struct Fixup {
        size_t patchPos;
        int labelId;
    };

    std::vector<uint8_t> code_;
    std::vector<size_t> labelOffsets_;
    std::vector<bool> labelBound_;
    std::vector<Fixup> fixups_;
    std::vector<MachineReloc> relocs_;
    bool recordAsm_ = false;
    std::string listing_;

    void emit8(uint8_t b) { code_.push_back(b); }
    void emit32(uint32_t v);
    void emit64(uint64_t v);
    void emitRex(bool w, bool r, bool x, bool b);
    void emitModRM(uint8_t mod, uint8_t reg, uint8_t rm);
    void emitMemOp(uint8_t regField, Reg64 base, int32_t disp);
    void logAsm(const std::string& s);
    static const char* regName(Reg64 r);
    static const char* ccName(CondCode cc);
};

} // namespace hexal
