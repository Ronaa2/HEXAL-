#include "backend/x86_64_codegen.hpp"
#include "runtime/hx_runtime.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace hexal {

X86_64CodeGen::X86_64CodeGen(TargetABI abi, bool emitAsm)
    : abi_(abi), emitAsm_(emitAsm), a_(emitAsm) {}

size_t X86_64CodeGen::addRodataString(const std::string& s) {
    size_t off = rodata_.size();
    rodata_.insert(rodata_.end(), s.begin(), s.end());
    rodata_.push_back(0);
    return off;
}

void X86_64CodeGen::setCallArgReg(int idx, Reg64 src) {
    if (abi_ == TargetABI::WindowsX64) {
        switch (idx) {
            case 0: a_.mov(Reg64::RCX, src); break;
            case 1: a_.mov(Reg64::RDX, src); break;
            case 2: a_.mov(Reg64::R8, src); break;
            case 3: a_.mov(Reg64::R9, src); break;
            default: a_.movStore64(Reg64::RSP, 32 + (idx - 4) * 8, src); break;
        }
    } else {
        switch (idx) {
            case 0: a_.mov(Reg64::RDI, src); break;
            case 1: a_.mov(Reg64::RSI, src); break;
            case 2: a_.mov(Reg64::RDX, src); break;
            case 3: a_.mov(Reg64::RCX, src); break;
            case 4: a_.mov(Reg64::R8, src); break;
            case 5: a_.mov(Reg64::R9, src); break;
            default: a_.movStore64(Reg64::RSP, (idx - 6) * 8, src); break;
        }
    }
}

void X86_64CodeGen::setCallArgImm(int idx, int64_t imm) {
    auto loadInto = [&](Reg64 dst) {
        if (imm == 0) a_.xorReg32(dst, dst);
        else if (imm > 0 && imm <= 0x7FFFFFFFLL) a_.movImm32(dst, static_cast<uint32_t>(imm));
        else a_.movImm64(dst, static_cast<uint64_t>(imm));
    };
    if (abi_ == TargetABI::WindowsX64) {
        switch (idx) {
            case 0: loadInto(Reg64::RCX); break;
            case 1: loadInto(Reg64::RDX); break;
            case 2: loadInto(Reg64::R8); break;
            case 3: loadInto(Reg64::R9); break;
            default:
                loadInto(Reg64::RAX);
                a_.movStore64(Reg64::RSP, 32 + (idx - 4) * 8, Reg64::RAX);
                break;
        }
    } else {
        switch (idx) {
            case 0: loadInto(Reg64::RDI); break;
            case 1: loadInto(Reg64::RSI); break;
            case 2: loadInto(Reg64::RDX); break;
            case 3: loadInto(Reg64::RCX); break;
            case 4: loadInto(Reg64::R8); break;
            case 5: loadInto(Reg64::R9); break;
            default:
                loadInto(Reg64::RAX);
                a_.movStore64(Reg64::RSP, (idx - 6) * 8, Reg64::RAX);
                break;
        }
    }
}

void X86_64CodeGen::setCallArgLea(int idx, Reg64 base, int32_t disp) {
    if (abi_ == TargetABI::WindowsX64) {
        switch (idx) {
            case 0: a_.lea(Reg64::RCX, base, disp); break;
            case 1: a_.lea(Reg64::RDX, base, disp); break;
            case 2: a_.lea(Reg64::R8, base, disp); break;
            case 3: a_.lea(Reg64::R9, base, disp); break;
            default:
                a_.lea(Reg64::RAX, base, disp);
                a_.movStore64(Reg64::RSP, 32 + (idx - 4) * 8, Reg64::RAX);
                break;
        }
    } else {
        switch (idx) {
            case 0: a_.lea(Reg64::RDI, base, disp); break;
            case 1: a_.lea(Reg64::RSI, base, disp); break;
            case 2: a_.lea(Reg64::RDX, base, disp); break;
            case 3: a_.lea(Reg64::RCX, base, disp); break;
            case 4: a_.lea(Reg64::R8, base, disp); break;
            case 5: a_.lea(Reg64::R9, base, disp); break;
            default:
                a_.lea(Reg64::RAX, base, disp);
                a_.movStore64(Reg64::RSP, (idx - 6) * 8, Reg64::RAX);
                break;
        }
    }
}

void X86_64CodeGen::setCallArgRodata(int idx, size_t rodataOff) {
    if (abi_ == TargetABI::WindowsX64) {
        switch (idx) {
            case 0: a_.leaRodata(Reg64::RCX, rodataOff); break;
            case 1: a_.leaRodata(Reg64::RDX, rodataOff); break;
            case 2: a_.leaRodata(Reg64::R8, rodataOff); break;
            case 3: a_.leaRodata(Reg64::R9, rodataOff); break;
            default:
                a_.leaRodata(Reg64::RAX, rodataOff);
                a_.movStore64(Reg64::RSP, 32 + (idx - 4) * 8, Reg64::RAX);
                break;
        }
    } else {
        switch (idx) {
            case 0: a_.leaRodata(Reg64::RDI, rodataOff); break;
            case 1: a_.leaRodata(Reg64::RSI, rodataOff); break;
            case 2: a_.leaRodata(Reg64::RDX, rodataOff); break;
            case 3: a_.leaRodata(Reg64::RCX, rodataOff); break;
            case 4: a_.leaRodata(Reg64::R8, rodataOff); break;
            case 5: a_.leaRodata(Reg64::R9, rodataOff); break;
            default:
                a_.leaRodata(Reg64::RAX, rodataOff);
                a_.movStore64(Reg64::RSP, (idx - 6) * 8, Reg64::RAX);
                break;
        }
    }
}

void X86_64CodeGen::setCallArgFunc(int idx, size_t funcIdx) {
    if (abi_ == TargetABI::WindowsX64) {
        switch (idx) {
            case 0: a_.leaFunc(Reg64::RCX, funcIdx); break;
            case 1: a_.leaFunc(Reg64::RDX, funcIdx); break;
            case 2: a_.leaFunc(Reg64::R8, funcIdx); break;
            case 3: a_.leaFunc(Reg64::R9, funcIdx); break;
            default:
                a_.leaFunc(Reg64::RAX, funcIdx);
                a_.movStore64(Reg64::RSP, 32 + (idx - 4) * 8, Reg64::RAX);
                break;
        }
    } else {
        switch (idx) {
            case 0: a_.leaFunc(Reg64::RDI, funcIdx); break;
            case 1: a_.leaFunc(Reg64::RSI, funcIdx); break;
            case 2: a_.leaFunc(Reg64::RDX, funcIdx); break;
            case 3: a_.leaFunc(Reg64::RCX, funcIdx); break;
            case 4: a_.leaFunc(Reg64::R8, funcIdx); break;
            case 5: a_.leaFunc(Reg64::R9, funcIdx); break;
            default:
                a_.leaFunc(Reg64::RAX, funcIdx);
                a_.movStore64(Reg64::RSP, (idx - 6) * 8, Reg64::RAX);
                break;
        }
    }
}

void X86_64CodeGen::emitCallRT(size_t rtOffset) {
    a_.callMem(Reg64::RBX, static_cast<int32_t>(rtOffset));
}

void X86_64CodeGen::emitCheckExc(int excLabel) {
    a_.cmpMem8Imm(Reg64::RBX, static_cast<int32_t>(offsetof(HxRuntimeAPI, has_exception)), 0);
    a_.jcc(CondCode::NE, excLabel);
}

void X86_64CodeGen::emitReleaseIfHeap(int32_t disp) {
    int skipLbl = a_.newLabel();
    a_.cmpMem32Imm(Reg64::RBP, disp + 4, 0);
    a_.jcc(CondCode::E, skipLbl);
    setCallArgLea(0, Reg64::RBP, disp);
    emitCallRT(offsetof(HxRuntimeAPI, release));
    a_.bindLabel(skipLbl);
}

void X86_64CodeGen::emitStoreImmVal(int32_t disp, uint32_t kind, uint64_t payload) {
    emitReleaseIfHeap(disp);
    a_.movStoreImm32(Reg64::RBP, disp + 0, static_cast<int32_t>(kind));
    a_.movStoreImm32(Reg64::RBP, disp + 4, 0);
    if (payload <= 0x7FFFFFFFULL) {
        a_.movStoreImm64Sext(Reg64::RBP, disp + 8, static_cast<int32_t>(payload));
    } else {
        a_.movImm64(Reg64::RAX, payload);
        a_.movStore64(Reg64::RBP, disp + 8, Reg64::RAX);
    }
}

void X86_64CodeGen::emitCopyArgListToBuf(const std::vector<int>& regs, int32_t argBufDisp) {
    for (size_t i = 0; i < regs.size(); ++i) {
        int32_t srcD = slotDisp(regs[i]);
        int32_t dstD = argBufDisp + static_cast<int32_t>(i) * 16;
        a_.movLoad64(Reg64::RAX, Reg64::RBP, srcD);
        a_.movStore64(Reg64::RBP, dstD, Reg64::RAX);
        a_.movLoad64(Reg64::RAX, Reg64::RBP, srcD + 8);
        a_.movStore64(Reg64::RBP, dstD + 8, Reg64::RAX);
    }
}

CompiledNativeUnit X86_64CodeGen::compiler(const IRModule& mod) {
    rodata_.clear();
    stringOffsets_.clear();
    funcOffsets_.clear();
    funcOffsets_.resize(mod.functions.size(), 0);

    // Intern all IR strings into .hxdata
    for (const auto& s : mod.strings) {
        stringOffsets_.push_back(addRodataString(s));
    }
    if (rodata_.empty()) rodata_.push_back(0);

    for (size_t i = 0; i < mod.functions.size(); ++i) {
        // Align each function start to 16 bytes for CPU decode efficiency
        while ((a_.pos() & 15) != 0) a_.nop();
        funcOffsets_[i] = a_.pos();
        compileFunction(mod, i);
    }

    // Resolve intra-code CodeToCodeRel32 relocations now that all funcOffsets_ are known!
    // Keep CodeToRodataRel32 for the PE/ELF/Mach-O linker (since .hxdata RVA is assigned at link time).
    std::vector<MachineReloc> remainingRelocs;
    auto& codeBytes = a_.bytesMut();
    for (const auto& rel : a_.relocs()) {
        if (rel.kind == RelocKind::CodeToCodeRel32) {
            int64_t target = static_cast<int64_t>(funcOffsets_[rel.targetIndex]);
            int64_t nextRip = static_cast<int64_t>(rel.codeOffset + 4);
            int32_t disp = static_cast<int32_t>(target - nextRip);
            uint32_t u = static_cast<uint32_t>(disp);
            codeBytes[rel.codeOffset + 0] = static_cast<uint8_t>(u & 0xFF);
            codeBytes[rel.codeOffset + 1] = static_cast<uint8_t>((u >> 8) & 0xFF);
            codeBytes[rel.codeOffset + 2] = static_cast<uint8_t>((u >> 16) & 0xFF);
            codeBytes[rel.codeOffset + 3] = static_cast<uint8_t>((u >> 24) & 0xFF);
        } else {
            remainingRelocs.push_back(rel);
        }
    }

    CompiledNativeUnit unit;
    unit.code = a_.bytes();
    unit.rodata = rodata_;
    unit.funcOffsets = funcOffsets_;
    unit.relocs = std::move(remainingRelocs);
    unit.entryOffset = funcOffsets_[static_cast<size_t>(mod.entryFuncIdx)];
    unit.globalCount = static_cast<uint64_t>(std::max(mod.globalCount, 16));
    unit.asmListing = a_.asmListing();
    return unit;
}

void X86_64CodeGen::compileFunction(const IRModule& mod, size_t funcIdx) {
    const IRFunc& fn = mod.functions[funcIdx];
    a_.note("========================================");
    a_.note("fonction " + fn.nom + " (" + fn.nomAffiche + ")");

    int numRegs = std::max(fn.numRegs, 1);
    int maxCallArgs = 1;
    for (const auto& ins : fn.code) {
        if (static_cast<int>(ins.regs.size()) > maxCallArgs) maxCallArgs = static_cast<int>(ins.regs.size());
    }

    // Stack frame layout (rbp is 16-byte aligned; 6 saved regs = 48 bytes below rbp):
    //   [rbp - 48 - 16*numRegs .. rbp - 49]                         : local HxVal registers
    //   [rbp - 48 - 16*numRegs - 16*maxCallArgs .. ...]             : outgoing call argBuf
    //   [rsp .. rsp + 63]                                           : outgoing shadow + stack args (64 bytes)
    int32_t regsBytes = 16 * numRegs;
    int32_t argBufBytes = 16 * maxCallArgs;
    int32_t argBufDisp = -(48 + regsBytes + argBufBytes);
    int32_t tempScratchDisp = argBufDisp - 16;
    int32_t frameSize = regsBytes + argBufBytes + 16 + 64;
    frameSize = (frameSize + 15) & ~15;

    size_t fnNameOff = addRodataString(fn.nomAffiche);
    size_t fileNameOff = addRodataString(fn.fichier);

    // --- Prologue ---
    a_.push(Reg64::RBP);
    a_.mov(Reg64::RBP, Reg64::RSP);
    a_.push(Reg64::RBX);
    a_.push(Reg64::R12);
    a_.push(Reg64::R13);
    a_.push(Reg64::R14);
    a_.push(Reg64::R15);
    a_.push(Reg64::RDI);

    if (abi_ == TargetABI::WindowsX64) {
        a_.mov(Reg64::RBX, Reg64::RCX);              // rt
        a_.mov(Reg64::R14, Reg64::RDX);              // args
        a_.mov(Reg64::R12, Reg64::R8);               // ret_out
        a_.mov(Reg64::R13, Reg64::R9);               // env
        a_.movLoad64(Reg64::R15, Reg64::RBP, 48);    // argc
    } else {
        a_.mov(Reg64::RBX, Reg64::RDI);              // rt
        a_.mov(Reg64::R14, Reg64::RSI);              // args
        a_.mov(Reg64::R12, Reg64::RDX);              // ret_out
        a_.mov(Reg64::R13, Reg64::RCX);              // env
        a_.mov(Reg64::R15, Reg64::R8);               // argc
    }

    // Windows stack guard-page probing if frameSize >= 4096
    if (frameSize >= 4096) {
        int32_t rem = frameSize;
        while (rem >= 4096) {
            a_.subImm32(Reg64::RSP, 4096);
            a_.movStore64(Reg64::RSP, 0, Reg64::RAX); // touch guard page
            rem -= 4096;
        }
        if (rem > 0) a_.subImm32(Reg64::RSP, rem);
    } else {
        a_.subImm32(Reg64::RSP, frameSize);
    }

    // Zero-initialize all virtual HxVal registers so ARC release/copy_val is always safe
    a_.cld();
    a_.xorReg32(Reg64::RAX, Reg64::RAX);
    a_.lea(Reg64::RDI, Reg64::RBP, -(48 + regsBytes));
    a_.movImm32(Reg64::RCX, static_cast<uint32_t>(numRegs * 2));
    a_.repStosq();

    // Map IR labels to assembler labels
    std::vector<int> irLabels(static_cast<size_t>(fn.numLabels), 0);
    for (int i = 0; i < fn.numLabels; ++i) irLabels[static_cast<size_t>(i)] = a_.newLabel();
    int cleanupLabel = a_.newLabel();
    int epilogueRawLabel = a_.newLabel();

    // Push HEXAL call frame (for stack traces & recursion guard)
    setCallArgReg(0, Reg64::RBX);
    setCallArgRodata(1, fnNameOff);
    setCallArgRodata(2, fileNameOff);
    setCallArgImm(3, fn.ligneDebut);
    emitCallRT(offsetof(HxRuntimeAPI, frame_push));
    emitCheckExc(epilogueRawLabel);

    std::vector<int> tryStack;
    auto activeExcTarget = [&]() -> int {
        return tryStack.empty() ? cleanupLabel : irLabels[static_cast<size_t>(tryStack.back())];
    };

    // --- Emit IR instructions ---
    for (const auto& ins : fn.code) {
        switch (ins.op) {
            case IROp::LABEL:
                a_.bindLabel(irLabels[static_cast<size_t>(ins.labelId)]);
                break;
            case IROp::TRY_ENTER:
                tryStack.push_back(ins.labelId);
                break;
            case IROp::TRY_LEAVE:
                if (!tryStack.empty()) tryStack.pop_back();
                break;
            case IROp::SET_LINE:
                setCallArgReg(0, Reg64::RBX);
                setCallArgImm(1, ins.immI);
                emitCallRT(offsetof(HxRuntimeAPI, frame_line));
                break;

            case IROp::CONST_NUL:
                emitStoreImmVal(slotDisp(ins.dst), HX_NUL, 0);
                break;
            case IROp::CONST_BOOL:
                emitStoreImmVal(slotDisp(ins.dst), HX_BOOL, ins.immI ? 1 : 0);
                break;
            case IROp::CONST_INT:
                emitStoreImmVal(slotDisp(ins.dst), HX_ENTIER, static_cast<uint64_t>(ins.immI));
                break;
            case IROp::CONST_FLOAT: {
                uint64_t bits = 0;
                std::memcpy(&bits, &ins.immF, sizeof(double));
                emitStoreImmVal(slotDisp(ins.dst), HX_DECIMAL, bits);
                break;
            }
            case IROp::CONST_STR: {
                size_t soff = stringOffsets_[static_cast<size_t>(ins.strIdx)];
                size_t slen = mod.strings[static_cast<size_t>(ins.strIdx)].size();
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, soff);
                setCallArgImm(2, static_cast<int64_t>(slen));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, make_str));
                break;
            }
            case IROp::MOV: {
                if (ins.dst != ins.a) {
                    // Fast inline copy for non-heap values when dst is also non-heap!
                    int slowLbl = a_.newLabel();
                    int doneLbl = a_.newLabel();
                    a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a) + 4, 0);
                    a_.jcc(CondCode::NE, slowLbl);
                    a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                    a_.jcc(CondCode::NE, slowLbl);
                    a_.movLoad64(Reg64::RAX, Reg64::RBP, slotDisp(ins.a));
                    a_.movStore64(Reg64::RBP, slotDisp(ins.dst), Reg64::RAX);
                    a_.movLoad64(Reg64::RAX, Reg64::RBP, slotDisp(ins.a) + 8);
                    a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                    a_.jmp(doneLbl);
                    a_.bindLabel(slowLbl);
                    setCallArgLea(0, Reg64::RBP, slotDisp(ins.dst));
                    setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                    emitCallRT(offsetof(HxRuntimeAPI, copy_val));
                    a_.bindLabel(doneLbl);
                }
                break;
            }

            case IROp::LOAD_ARG: {
                int nulLbl = a_.newLabel();
                int doneLbl = a_.newLabel();
                a_.movImm64(Reg64::RAX, static_cast<uint64_t>(ins.immI));
                a_.cmp(Reg64::R15, Reg64::RAX);
                a_.jcc(CondCode::LE, nulLbl); // if argc <= argIdx -> nul
                a_.test(Reg64::R14, Reg64::R14);
                a_.jcc(CondCode::E, nulLbl);
                setCallArgLea(0, Reg64::RBP, slotDisp(ins.dst));
                setCallArgLea(1, Reg64::R14, static_cast<int32_t>(ins.immI * 16));
                emitCallRT(offsetof(HxRuntimeAPI, copy_val));
                a_.jmp(doneLbl);
                a_.bindLabel(nulLbl);
                emitStoreImmVal(slotDisp(ins.dst), HX_NUL, 0);
                a_.bindLabel(doneLbl);
                break;
            }
            case IROp::ARG_COUNT: {
                emitReleaseIfHeap(slotDisp(ins.dst));
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_ENTIER);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::R15);
                break;
            }
            case IROp::LOAD_GLOBAL:
                setCallArgReg(0, Reg64::RBX);
                setCallArgImm(1, ins.immI);
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, global_get));
                break;
            case IROp::STORE_GLOBAL:
                setCallArgReg(0, Reg64::RBX);
                setCallArgImm(1, ins.immI);
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, global_set));
                break;
            case IROp::LOAD_CAPTURE:
                setCallArgReg(0, Reg64::RBX);
                setCallArgReg(1, Reg64::R13);
                setCallArgImm(2, ins.immI);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, capture_get));
                break;
            case IROp::STORE_CAPTURE:
                setCallArgReg(0, Reg64::RBX);
                setCallArgReg(1, Reg64::R13);
                setCallArgImm(2, ins.immI);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, capture_set));
                break;
            case IROp::MAKE_CELL:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, make_cell));
                break;
            case IROp::CELL_GET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, cell_get));
                break;
            case IROp::CELL_SET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.b));
                emitCallRT(offsetof(HxRuntimeAPI, cell_set));
                break;

            // --- Fast-path native integer arithmetic (ADD, SUB, MUL) ---
            case IROp::ADD:
            case IROp::SUB:
            case IROp::MUL: {
                int slowLbl = a_.newLabel();
                int doneLbl = a_.newLabel();
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a), HX_ENTIER);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.b), HX_ENTIER);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.jcc(CondCode::NE, slowLbl);
                a_.movLoad64(Reg64::RAX, Reg64::RBP, slotDisp(ins.a) + 8);
                a_.movLoad64(Reg64::RCX, Reg64::RBP, slotDisp(ins.b) + 8);
                if (ins.op == IROp::ADD) a_.add(Reg64::RAX, Reg64::RCX);
                else if (ins.op == IROp::SUB) a_.sub(Reg64::RAX, Reg64::RCX);
                else a_.imul(Reg64::RAX, Reg64::RCX);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_ENTIER);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                a_.jmp(doneLbl);

                a_.bindLabel(slowLbl);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.b));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(ins.op == IROp::ADD ? offsetof(HxRuntimeAPI, op_add)
                         : (ins.op == IROp::SUB ? offsetof(HxRuntimeAPI, op_sub)
                                                : offsetof(HxRuntimeAPI, op_mul)));
                emitCheckExc(activeExcTarget());
                a_.bindLabel(doneLbl);
                break;
            }

            case IROp::DIV:
            case IROp::FLOORDIV:
            case IROp::MOD:
            case IROp::POW:
            case IROp::OP_IN: {
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.b));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                size_t off = offsetof(HxRuntimeAPI, op_div);
                if (ins.op == IROp::FLOORDIV) off = offsetof(HxRuntimeAPI, op_floordiv);
                else if (ins.op == IROp::MOD) off = offsetof(HxRuntimeAPI, op_mod);
                else if (ins.op == IROp::POW) off = offsetof(HxRuntimeAPI, op_pow);
                else if (ins.op == IROp::OP_IN) off = offsetof(HxRuntimeAPI, op_in);
                emitCallRT(off);
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::NEG: {
                int slowLbl = a_.newLabel();
                int doneLbl = a_.newLabel();
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a), HX_ENTIER);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.jcc(CondCode::NE, slowLbl);
                a_.xorReg32(Reg64::RAX, Reg64::RAX);
                a_.movLoad64(Reg64::RCX, Reg64::RBP, slotDisp(ins.a) + 8);
                a_.sub(Reg64::RAX, Reg64::RCX);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_ENTIER);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                a_.jmp(doneLbl);
                a_.bindLabel(slowLbl);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, op_neg));
                emitCheckExc(activeExcTarget());
                a_.bindLabel(doneLbl);
                break;
            }
            case IROp::NOT: {
                int slowLbl = a_.newLabel();
                int doneLbl = a_.newLabel();
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a), HX_BOOL);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a) + 8, 0);
                a_.setccAl(CondCode::E);
                a_.movzxEaxAl();
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_BOOL);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                a_.jmp(doneLbl);
                a_.bindLabel(slowLbl);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, op_not));
                emitCheckExc(activeExcTarget());
                a_.bindLabel(doneLbl);
                break;
            }

            // --- Fast-path native integer comparisons ---
            case IROp::EQ:
            case IROp::NEQ:
            case IROp::LT:
            case IROp::LE:
            case IROp::GT:
            case IROp::GE: {
                int slowLbl = a_.newLabel();
                int doneLbl = a_.newLabel();
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a), HX_ENTIER);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.b), HX_ENTIER);
                a_.jcc(CondCode::NE, slowLbl);
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.jcc(CondCode::NE, slowLbl);
                a_.movLoad64(Reg64::RAX, Reg64::RBP, slotDisp(ins.a) + 8);
                a_.movLoad64(Reg64::RCX, Reg64::RBP, slotDisp(ins.b) + 8);
                a_.cmp(Reg64::RAX, Reg64::RCX);
                CondCode cc = CondCode::E;
                if (ins.op == IROp::NEQ) cc = CondCode::NE;
                else if (ins.op == IROp::LT) cc = CondCode::L;
                else if (ins.op == IROp::LE) cc = CondCode::LE;
                else if (ins.op == IROp::GT) cc = CondCode::G;
                else if (ins.op == IROp::GE) cc = CondCode::GE;
                a_.setccAl(cc);
                a_.movzxEaxAl();
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_BOOL);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                a_.jmp(doneLbl);

                a_.bindLabel(slowLbl);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.b));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                size_t off = offsetof(HxRuntimeAPI, op_eq);
                if (ins.op == IROp::NEQ) off = offsetof(HxRuntimeAPI, op_neq);
                else if (ins.op == IROp::LT) off = offsetof(HxRuntimeAPI, op_lt);
                else if (ins.op == IROp::LE) off = offsetof(HxRuntimeAPI, op_le);
                else if (ins.op == IROp::GT) off = offsetof(HxRuntimeAPI, op_gt);
                else if (ins.op == IROp::GE) off = offsetof(HxRuntimeAPI, op_ge);
                emitCallRT(off);
                emitCheckExc(activeExcTarget());
                a_.bindLabel(doneLbl);
                break;
            }

            case IROp::MAKE_LIST:
            case IROp::MAKE_DICT:
            case IROp::MAKE_KWARGS:
            case IROp::MAKE_TUPLE:
            case IROp::MAKE_SET:
            case IROp::FORMAT_STR: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                if (ins.regs.empty()) setCallArgImm(1, 0);
                else setCallArgLea(1, Reg64::RBP, argBufDisp);
                int64_t cnt = (ins.op == IROp::MAKE_DICT || ins.op == IROp::MAKE_KWARGS)
                              ? static_cast<int64_t>(ins.regs.size() / 2)
                              : static_cast<int64_t>(ins.regs.size());
                setCallArgImm(2, cnt);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                size_t off = offsetof(HxRuntimeAPI, make_list);
                if (ins.op == IROp::MAKE_DICT) off = offsetof(HxRuntimeAPI, make_dict);
                else if (ins.op == IROp::MAKE_KWARGS) off = offsetof(HxRuntimeAPI, make_kwargs);
                else if (ins.op == IROp::MAKE_TUPLE) off = offsetof(HxRuntimeAPI, make_tuple);
                else if (ins.op == IROp::MAKE_SET) off = offsetof(HxRuntimeAPI, make_set);
                else if (ins.op == IROp::FORMAT_STR) off = offsetof(HxRuntimeAPI, format_str);
                emitCallRT(off);
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::INDEX_GET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.b));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, index_get));
                emitCheckExc(activeExcTarget());
                break;

            case IROp::INDEX_SET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.b));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.c));
                emitCallRT(offsetof(HxRuntimeAPI, index_set));
                emitCheckExc(activeExcTarget());
                break;

            case IROp::SLICE_GET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.regs[0]));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.regs[1]));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.regs[2]));
                setCallArgLea(4, Reg64::RBP, slotDisp(ins.regs[3]));
                setCallArgLea(5, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, slice_get));
                emitCheckExc(activeExcTarget());
                break;

            case IROp::ITER_BEGIN:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.b));
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, iter_begin));
                emitCheckExc(activeExcTarget());
                // Save RAX across potential release call
                a_.movStore64(Reg64::RBP, tempScratchDisp, Reg64::RAX);
                emitReleaseIfHeap(slotDisp(ins.dst));
                a_.movLoad64(Reg64::RAX, Reg64::RBP, tempScratchDisp);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_ENTIER);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                break;

            case IROp::ITER_ITEM:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.b));
                emitCallRT(offsetof(HxRuntimeAPI, to_i64));
                emitCheckExc(activeExcTarget());
                // RAX = index
                setCallArgReg(2, Reg64::RAX);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, iter_item));
                break;

            case IROp::MAKE_CLOSURE: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                setCallArgFunc(1, static_cast<size_t>(ins.funcIdx));
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgImm(3, ins.immI);
                if (ins.regs.empty()) setCallArgImm(4, 0);
                else setCallArgLea(4, Reg64::RBP, argBufDisp);
                setCallArgImm(5, static_cast<int64_t>(ins.regs.size()));
                setCallArgLea(6, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, make_closure));
                break;
            }

            case IROp::CALL_DIRECT: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                if (ins.regs.empty()) setCallArgImm(1, 0);
                else setCallArgLea(1, Reg64::RBP, argBufDisp);
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                setCallArgImm(3, 0); // env = nullptr
                setCallArgImm(4, static_cast<int64_t>(ins.regs.size()));
                a_.callFunc(static_cast<size_t>(ins.funcIdx));
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::CALL_VAL: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                if (ins.regs.empty()) setCallArgImm(2, 0);
                else setCallArgLea(2, Reg64::RBP, argBufDisp);
                setCallArgImm(3, static_cast<int64_t>(ins.regs.size()));
                setCallArgLea(4, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, call_val));
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::CALL_BUILTIN: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                if (ins.regs.empty()) setCallArgImm(2, 0);
                else setCallArgLea(2, Reg64::RBP, argBufDisp);
                setCallArgImm(3, static_cast<int64_t>(ins.regs.size()));
                setCallArgLea(4, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, builtin_call));
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::CALL_METHOD: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                if (ins.regs.empty()) setCallArgImm(3, 0);
                else setCallArgLea(3, Reg64::RBP, argBufDisp);
                setCallArgImm(4, static_cast<int64_t>(ins.regs.size()));
                setCallArgLea(5, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, method_call));
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::CALL_SUPER: {
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgRodata(3, stringOffsets_[static_cast<size_t>(ins.strIdx2)]);
                if (ins.regs.empty()) setCallArgImm(4, 0);
                else setCallArgLea(4, Reg64::RBP, argBufDisp);
                setCallArgImm(5, static_cast<int64_t>(ins.regs.size()));
                setCallArgLea(6, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, super_call));
                emitCheckExc(activeExcTarget());
                break;
            }

            case IROp::ATTR_GET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, attr_get));
                emitCheckExc(activeExcTarget());
                break;

            case IROp::ATTR_SET:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.b));
                emitCallRT(offsetof(HxRuntimeAPI, attr_set));
                emitCheckExc(activeExcTarget());
                break;

            case IROp::REG_CLASS:
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx2)]);
                setCallArgImm(3, ins.immI);
                emitCallRT(offsetof(HxRuntimeAPI, register_class));
                break;

            case IROp::REG_METHOD:
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx2)]);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, register_method));
                break;

            case IROp::REG_FIELD:
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx2)]);
                setCallArgLea(3, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, register_field));
                break;

            case IROp::MAKE_ENUM:
                emitCopyArgListToBuf(ins.regs, argBufDisp);
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgRodata(2, stringOffsets_[static_cast<size_t>(ins.strIdx2)]);
                if (ins.regs.empty()) setCallArgImm(3, 0);
                else setCallArgLea(3, Reg64::RBP, argBufDisp);
                setCallArgImm(4, static_cast<int64_t>(ins.regs.size()));
                setCallArgLea(5, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, make_enum));
                break;

            case IROp::LOAD_STDLIB:
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, get_stdlib));
                emitCheckExc(activeExcTarget());
                break;

            case IROp::JMP:
                a_.jmp(irLabels[static_cast<size_t>(ins.labelId)]);
                break;

            case IROp::JMP_IF_FALSE:
            case IROp::JMP_IF_TRUE: {
                // Fast inline check when value is already HX_BOOL!
                int slowLbl = a_.newLabel();
                int testLbl = a_.newLabel();
                a_.cmpMem32Imm(Reg64::RBP, slotDisp(ins.a), HX_BOOL);
                a_.jcc(CondCode::NE, slowLbl);
                a_.movLoad64(Reg64::RAX, Reg64::RBP, slotDisp(ins.a) + 8);
                a_.jmp(testLbl);
                a_.bindLabel(slowLbl);
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, to_bool));
                a_.bindLabel(testLbl);
                a_.test(Reg64::RAX, Reg64::RAX);
                a_.jcc(ins.op == IROp::JMP_IF_FALSE ? CondCode::E : CondCode::NE,
                       irLabels[static_cast<size_t>(ins.labelId)]);
                break;
            }

            case IROp::RET: {
                int skipCopy = a_.newLabel();
                a_.test(Reg64::R12, Reg64::R12);
                a_.jcc(CondCode::E, skipCopy);
                setCallArgReg(0, Reg64::R12);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, copy_val));
                a_.bindLabel(skipCopy);
                a_.jmp(cleanupLabel);
                break;
            }

            case IROp::THROW:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, throw_val));
                a_.jmp(activeExcTarget());
                break;

            case IROp::CATCH_CHECK:
                setCallArgReg(0, Reg64::RBX);
                setCallArgRodata(1, stringOffsets_[static_cast<size_t>(ins.strIdx)]);
                setCallArgLea(2, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, catch_check));
                a_.movStore64(Reg64::RBP, tempScratchDisp, Reg64::RAX);
                emitReleaseIfHeap(slotDisp(ins.dst));
                a_.movLoad64(Reg64::RAX, Reg64::RBP, tempScratchDisp);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 0, HX_BOOL);
                a_.movStoreImm32(Reg64::RBP, slotDisp(ins.dst) + 4, 0);
                a_.movStore64(Reg64::RBP, slotDisp(ins.dst) + 8, Reg64::RAX);
                break;

            case IROp::GET_EXC:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.dst));
                emitCallRT(offsetof(HxRuntimeAPI, get_exc));
                break;

            case IROp::CLEAR_EXC:
                setCallArgReg(0, Reg64::RBX);
                emitCallRT(offsetof(HxRuntimeAPI, clear_exc));
                break;

            case IROp::RESTORE_EXC:
                setCallArgReg(0, Reg64::RBX);
                setCallArgLea(1, Reg64::RBP, slotDisp(ins.a));
                emitCallRT(offsetof(HxRuntimeAPI, restore_exc));
                break;
        }
    }

    // --- Cleanup & Deterministic ARC Release Loop (uses callee-saved R14 & R15 on both ABIs!) ---
    a_.bindLabel(cleanupLabel);
    a_.lea(Reg64::R14, Reg64::RBP, -(48 + regsBytes));
    a_.movImm32(Reg64::R15, static_cast<uint32_t>(numRegs));
    int relLoop = a_.newLabel();
    int relNext = a_.newLabel();
    int relDone = a_.newLabel();

    a_.bindLabel(relLoop);
    a_.test(Reg64::R15, Reg64::R15);
    a_.jcc(CondCode::E, relDone);
    a_.cmpMem32Imm(Reg64::R14, 4, 0);
    a_.jcc(CondCode::E, relNext);
    setCallArgReg(0, Reg64::R14);
    emitCallRT(offsetof(HxRuntimeAPI, release));
    a_.bindLabel(relNext);
    a_.addImm32(Reg64::R14, 16);
    a_.subImm32(Reg64::R15, 1);
    a_.jmp(relLoop);
    a_.bindLabel(relDone);

    setCallArgReg(0, Reg64::RBX);
    emitCallRT(offsetof(HxRuntimeAPI, frame_pop));

    a_.bindLabel(epilogueRawLabel);
    a_.addImm32(Reg64::RSP, frameSize);
    a_.pop(Reg64::RDI);
    a_.pop(Reg64::R15);
    a_.pop(Reg64::R14);
    a_.pop(Reg64::R13);
    a_.pop(Reg64::R12);
    a_.pop(Reg64::RBX);
    a_.pop(Reg64::RBP);
    a_.ret();

    a_.resolveLocalLabels();
}

} // namespace hexal
