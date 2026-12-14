#include "backend/x86_64_asm.hpp"

#include <cstring>
#include <sstream>
#include <stdexcept>

namespace hexal {

const char* X86_64Assembler::regName(Reg64 r) {
    static const char* names[16] = {
        "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi",
        "r8","r9","r10","r11","r12","r13","r14","r15"
    };
    return names[static_cast<uint8_t>(r) & 15];
}

const char* X86_64Assembler::ccName(CondCode cc) {
    switch (cc) {
        case CondCode::E: return "e";
        case CondCode::NE: return "ne";
        case CondCode::L: return "l";
        case CondCode::GE: return "ge";
        case CondCode::LE: return "le";
        case CondCode::G: return "g";
    }
    return "?";
}

void X86_64Assembler::logAsm(const std::string& s) {
    if (recordAsm_) { listing_ += "    "; listing_ += s; listing_ += "\n"; }
}

void X86_64Assembler::note(const std::string& comment) {
    if (recordAsm_) { listing_ += "; "; listing_ += comment; listing_ += "\n"; }
}

void X86_64Assembler::emit32(uint32_t v) {
    emit8(static_cast<uint8_t>(v & 0xFF));
    emit8(static_cast<uint8_t>((v >> 8) & 0xFF));
    emit8(static_cast<uint8_t>((v >> 16) & 0xFF));
    emit8(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void X86_64Assembler::emit64(uint64_t v) {
    emit32(static_cast<uint32_t>(v & 0xFFFFFFFFu));
    emit32(static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFu));
}

void X86_64Assembler::emitRex(bool w, bool r, bool x, bool b) {
    uint8_t rex = 0x40 | (w ? 8 : 0) | (r ? 4 : 0) | (x ? 2 : 0) | (b ? 1 : 0);
    if (rex != 0x40) emit8(rex);
}

void X86_64Assembler::emitModRM(uint8_t mod, uint8_t reg, uint8_t rm) {
    emit8(static_cast<uint8_t>(((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7)));
}

void X86_64Assembler::emitMemOp(uint8_t regField, Reg64 base, int32_t disp) {
    uint8_t b = static_cast<uint8_t>(base) & 7;
    bool needSib = (b == 4); // RSP or R12 requires SIB byte 0x24
    if (disp == 0 && b != 5) { // RBP or R13 cannot use mod=00 without disp
        emitModRM(0, regField, b);
        if (needSib) emit8(0x24);
    } else if (disp >= -128 && disp <= 127) {
        emitModRM(1, regField, b);
        if (needSib) emit8(0x24);
        emit8(static_cast<uint8_t>(static_cast<int8_t>(disp)));
    } else {
        emitModRM(2, regField, b);
        if (needSib) emit8(0x24);
        emit32(static_cast<uint32_t>(disp));
    }
}

int X86_64Assembler::newLabel() {
    int id = static_cast<int>(labelOffsets_.size());
    labelOffsets_.push_back(0);
    labelBound_.push_back(false);
    return id;
}

void X86_64Assembler::bindLabel(int id) {
    labelOffsets_[static_cast<size_t>(id)] = code_.size();
    labelBound_[static_cast<size_t>(id)] = true;
    if (recordAsm_) listing_ += ".L" + std::to_string(id) + ":\n";
}

void X86_64Assembler::resolveLocalLabels() {
    for (const auto& fx : fixups_) {
        if (!labelBound_[static_cast<size_t>(fx.labelId)]) {
            throw std::runtime_error("Erreur interne de l'encodeur x86-64 : étiquette locale non liée " + std::to_string(fx.labelId));
        }
        int64_t target = static_cast<int64_t>(labelOffsets_[static_cast<size_t>(fx.labelId)]);
        int64_t nextRip = static_cast<int64_t>(fx.patchPos + 4);
        int32_t rel = static_cast<int32_t>(target - nextRip);
        uint32_t u = static_cast<uint32_t>(rel);
        code_[fx.patchPos + 0] = static_cast<uint8_t>(u & 0xFF);
        code_[fx.patchPos + 1] = static_cast<uint8_t>((u >> 8) & 0xFF);
        code_[fx.patchPos + 2] = static_cast<uint8_t>((u >> 16) & 0xFF);
        code_[fx.patchPos + 3] = static_cast<uint8_t>((u >> 24) & 0xFF);
    }
    fixups_.clear();
}

void X86_64Assembler::push(Reg64 r) {
    uint8_t id = static_cast<uint8_t>(r);
    if (id >= 8) emit8(0x41);
    emit8(0x50 + (id & 7));
    logAsm(std::string("push ") + regName(r));
}

void X86_64Assembler::pop(Reg64 r) {
    uint8_t id = static_cast<uint8_t>(r);
    if (id >= 8) emit8(0x41);
    emit8(0x58 + (id & 7));
    logAsm(std::string("pop ") + regName(r));
}

void X86_64Assembler::ret() { emit8(0xC3); logAsm("ret"); }
void X86_64Assembler::nop() { emit8(0x90); logAsm("nop"); }
void X86_64Assembler::cld() { emit8(0xFC); logAsm("cld"); }
void X86_64Assembler::repStosq() { emit8(0xF3); emit8(0x48); emit8(0xAB); logAsm("rep stosq"); }

void X86_64Assembler::mov(Reg64 dst, Reg64 src) {
    if (dst == src) return;
    uint8_t d = static_cast<uint8_t>(dst), s = static_cast<uint8_t>(src);
    emitRex(true, s >= 8, false, d >= 8);
    emit8(0x89);
    emitModRM(3, s, d);
    logAsm(std::string("mov ") + regName(dst) + ", " + regName(src));
}

void X86_64Assembler::movImm64(Reg64 dst, uint64_t imm) {
    uint8_t d = static_cast<uint8_t>(dst);
    emitRex(true, false, false, d >= 8);
    emit8(0xB8 + (d & 7));
    emit64(imm);
    if (recordAsm_) {
        std::ostringstream o; o << "mov " << regName(dst) << ", 0x" << std::hex << imm;
        logAsm(o.str());
    }
}

void X86_64Assembler::movImm32(Reg64 dst, uint32_t imm) {
    uint8_t d = static_cast<uint8_t>(dst);
    if (d >= 8) emit8(0x41);
    emit8(0xB8 + (d & 7));
    emit32(imm);
    if (recordAsm_) logAsm(std::string("mov ") + regName(dst) + ", " + std::to_string(imm));
}

void X86_64Assembler::xorReg32(Reg64 dst, Reg64 src) {
    uint8_t d = static_cast<uint8_t>(dst), s = static_cast<uint8_t>(src);
    emitRex(false, s >= 8, false, d >= 8);
    emit8(0x31);
    emitModRM(3, s, d);
    logAsm(std::string("xor ") + regName(dst) + ", " + regName(src));
}

void X86_64Assembler::movLoad64(Reg64 dst, Reg64 base, int32_t disp) {
    uint8_t d = static_cast<uint8_t>(dst), b = static_cast<uint8_t>(base);
    emitRex(true, d >= 8, false, b >= 8);
    emit8(0x8B);
    emitMemOp(d & 7, base, disp);
    if (recordAsm_) logAsm(std::string("mov ") + regName(dst) + ", qword [" + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "]");
}

void X86_64Assembler::movLoad32(Reg64 dst, Reg64 base, int32_t disp) {
    uint8_t d = static_cast<uint8_t>(dst), b = static_cast<uint8_t>(base);
    emitRex(false, d >= 8, false, b >= 8);
    emit8(0x8B);
    emitMemOp(d & 7, base, disp);
    if (recordAsm_) logAsm(std::string("mov ") + regName(dst) + ", dword [" + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "]");
}

void X86_64Assembler::movStore64(Reg64 base, int32_t disp, Reg64 src) {
    uint8_t s = static_cast<uint8_t>(src), b = static_cast<uint8_t>(base);
    emitRex(true, s >= 8, false, b >= 8);
    emit8(0x89);
    emitMemOp(s & 7, base, disp);
    if (recordAsm_) logAsm(std::string("mov qword [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "], " + regName(src));
}

void X86_64Assembler::movStore32(Reg64 base, int32_t disp, Reg64 src) {
    uint8_t s = static_cast<uint8_t>(src), b = static_cast<uint8_t>(base);
    emitRex(false, s >= 8, false, b >= 8);
    emit8(0x89);
    emitMemOp(s & 7, base, disp);
    if (recordAsm_) logAsm(std::string("mov dword [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "], " + regName(src));
}

void X86_64Assembler::movStoreImm32(Reg64 base, int32_t disp, int32_t imm) {
    uint8_t b = static_cast<uint8_t>(base);
    emitRex(false, false, false, b >= 8);
    emit8(0xC7);
    emitMemOp(0, base, disp);
    emit32(static_cast<uint32_t>(imm));
    if (recordAsm_) logAsm(std::string("mov dword [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "], " + std::to_string(imm));
}

void X86_64Assembler::movStoreImm64Sext(Reg64 base, int32_t disp, int32_t imm) {
    uint8_t b = static_cast<uint8_t>(base);
    emitRex(true, false, false, b >= 8);
    emit8(0xC7);
    emitMemOp(0, base, disp);
    emit32(static_cast<uint32_t>(imm));
    if (recordAsm_) logAsm(std::string("mov qword [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "], " + std::to_string(imm));
}

void X86_64Assembler::lea(Reg64 dst, Reg64 base, int32_t disp) {
    uint8_t d = static_cast<uint8_t>(dst), b = static_cast<uint8_t>(base);
    emitRex(true, d >= 8, false, b >= 8);
    emit8(0x8D);
    emitMemOp(d & 7, base, disp);
    if (recordAsm_) logAsm(std::string("lea ") + regName(dst) + ", [" + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "]");
}

void X86_64Assembler::leaRodata(Reg64 dst, size_t rodataOffset) {
    uint8_t d = static_cast<uint8_t>(dst);
    emitRex(true, d >= 8, false, false);
    emit8(0x8D);
    emitModRM(0, d & 7, 5); // RIP-relative
    relocs_.push_back({code_.size(), RelocKind::CodeToRodataRel32, rodataOffset});
    emit32(0);
    if (recordAsm_) logAsm(std::string("lea ") + regName(dst) + ", [rip + .hxdata+" + std::to_string(rodataOffset) + "]");
}

void X86_64Assembler::leaFunc(Reg64 dst, size_t funcIdx) {
    uint8_t d = static_cast<uint8_t>(dst);
    emitRex(true, d >= 8, false, false);
    emit8(0x8D);
    emitModRM(0, d & 7, 5); // RIP-relative
    relocs_.push_back({code_.size(), RelocKind::CodeToCodeRel32, funcIdx});
    emit32(0);
    if (recordAsm_) logAsm(std::string("lea ") + regName(dst) + ", [rip + func#" + std::to_string(funcIdx) + "]");
}

void X86_64Assembler::addImm32(Reg64 dst, int32_t imm) {
    uint8_t d = static_cast<uint8_t>(dst);
    emitRex(true, false, false, d >= 8);
    if (imm >= -128 && imm <= 127) {
        emit8(0x83);
        emitModRM(3, 0, d);
        emit8(static_cast<uint8_t>(static_cast<int8_t>(imm)));
    } else {
        emit8(0x81);
        emitModRM(3, 0, d);
        emit32(static_cast<uint32_t>(imm));
    }
    if (recordAsm_) logAsm(std::string("add ") + regName(dst) + ", " + std::to_string(imm));
}

void X86_64Assembler::subImm32(Reg64 dst, int32_t imm) {
    uint8_t d = static_cast<uint8_t>(dst);
    emitRex(true, false, false, d >= 8);
    if (imm >= -128 && imm <= 127) {
        emit8(0x83);
        emitModRM(3, 5, d);
        emit8(static_cast<uint8_t>(static_cast<int8_t>(imm)));
    } else {
        emit8(0x81);
        emitModRM(3, 5, d);
        emit32(static_cast<uint32_t>(imm));
    }
    if (recordAsm_) logAsm(std::string("sub ") + regName(dst) + ", " + std::to_string(imm));
}

void X86_64Assembler::add(Reg64 dst, Reg64 src) {
    uint8_t d = static_cast<uint8_t>(dst), s = static_cast<uint8_t>(src);
    emitRex(true, s >= 8, false, d >= 8);
    emit8(0x01);
    emitModRM(3, s, d);
    logAsm(std::string("add ") + regName(dst) + ", " + regName(src));
}

void X86_64Assembler::sub(Reg64 dst, Reg64 src) {
    uint8_t d = static_cast<uint8_t>(dst), s = static_cast<uint8_t>(src);
    emitRex(true, s >= 8, false, d >= 8);
    emit8(0x29);
    emitModRM(3, s, d);
    logAsm(std::string("sub ") + regName(dst) + ", " + regName(src));
}

void X86_64Assembler::imul(Reg64 dst, Reg64 src) {
    uint8_t d = static_cast<uint8_t>(dst), s = static_cast<uint8_t>(src);
    emitRex(true, d >= 8, false, s >= 8);
    emit8(0x0F); emit8(0xAF);
    emitModRM(3, d, s);
    logAsm(std::string("imul ") + regName(dst) + ", " + regName(src));
}

void X86_64Assembler::neg(Reg64 r) {
    uint8_t d = static_cast<uint8_t>(r);
    emitRex(true, false, false, d >= 8);
    emit8(0xF7);
    emitModRM(3, 3, d);
    logAsm(std::string("neg ") + regName(r));
}

void X86_64Assembler::cmp(Reg64 a, Reg64 b) {
    uint8_t da = static_cast<uint8_t>(a), sb = static_cast<uint8_t>(b);
    emitRex(true, sb >= 8, false, da >= 8);
    emit8(0x39);
    emitModRM(3, sb, da);
    logAsm(std::string("cmp ") + regName(a) + ", " + regName(b));
}

void X86_64Assembler::cmpMem32Imm(Reg64 base, int32_t disp, int32_t imm) {
    uint8_t b = static_cast<uint8_t>(base);
    emitRex(false, false, false, b >= 8);
    if (imm >= -128 && imm <= 127) {
        emit8(0x83);
        emitMemOp(7, base, disp);
        emit8(static_cast<uint8_t>(static_cast<int8_t>(imm)));
    } else {
        emit8(0x81);
        emitMemOp(7, base, disp);
        emit32(static_cast<uint32_t>(imm));
    }
    if (recordAsm_) logAsm(std::string("cmp dword [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "], " + std::to_string(imm));
}

void X86_64Assembler::cmpMem8Imm(Reg64 base, int32_t disp, uint8_t imm) {
    uint8_t b = static_cast<uint8_t>(base);
    emitRex(false, false, false, b >= 8);
    emit8(0x80);
    emitMemOp(7, base, disp);
    emit8(imm);
    if (recordAsm_) logAsm(std::string("cmp byte [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "], " + std::to_string(imm));
}

void X86_64Assembler::test(Reg64 a, Reg64 b) {
    uint8_t da = static_cast<uint8_t>(a), sb = static_cast<uint8_t>(b);
    emitRex(true, sb >= 8, false, da >= 8);
    emit8(0x85);
    emitModRM(3, sb, da);
    logAsm(std::string("test ") + regName(a) + ", " + regName(b));
}

void X86_64Assembler::setccAl(CondCode cc) {
    emit8(0x0F);
    emit8(static_cast<uint8_t>(0x90 | static_cast<uint8_t>(cc)));
    emit8(0xC0); // mod=3, reg=0, rm=0 (AL)
    logAsm(std::string("set") + ccName(cc) + " al");
}

void X86_64Assembler::movzxEaxAl() {
    emit8(0x0F); emit8(0xB6); emit8(0xC0);
    logAsm("movzx eax, al");
}

void X86_64Assembler::jmp(int labelId) {
    emit8(0xE9);
    fixups_.push_back({code_.size(), labelId});
    emit32(0);
    logAsm("jmp .L" + std::to_string(labelId));
}

void X86_64Assembler::jcc(CondCode cc, int labelId) {
    emit8(0x0F);
    emit8(static_cast<uint8_t>(0x80 | static_cast<uint8_t>(cc)));
    fixups_.push_back({code_.size(), labelId});
    emit32(0);
    logAsm(std::string("j") + ccName(cc) + " .L" + std::to_string(labelId));
}

void X86_64Assembler::callFunc(size_t funcIdx) {
    emit8(0xE8);
    relocs_.push_back({code_.size(), RelocKind::CodeToCodeRel32, funcIdx});
    emit32(0);
    logAsm("call func#" + std::to_string(funcIdx));
}

void X86_64Assembler::callMem(Reg64 base, int32_t disp) {
    uint8_t b = static_cast<uint8_t>(base);
    emitRex(false, false, false, b >= 8);
    emit8(0xFF);
    emitMemOp(2, base, disp);
    if (recordAsm_) logAsm(std::string("call qword [") + regName(base) + (disp >= 0 ? "+" : "") + std::to_string(disp) + "]");
}

} // namespace hexal
