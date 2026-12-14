#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace hexal {

enum class IROp {
    // Constants & Moves
    CONST_NUL,
    CONST_BOOL,
    CONST_INT,
    CONST_FLOAT,
    CONST_STR,
    MOV,

    // Parameters, Globals, Closures, Cells
    LOAD_ARG,
    ARG_COUNT,
    LOAD_GLOBAL,
    STORE_GLOBAL,
    LOAD_CAPTURE,
    STORE_CAPTURE,
    MAKE_CELL,
    CELL_GET,
    CELL_SET,

    // Operators
    ADD, SUB, MUL, DIV, FLOORDIV, MOD, POW,
    NEG, NOT,
    EQ, NEQ, LT, LE, GT, GE, OP_IN,

    // Collections & Strings
    MAKE_LIST,
    MAKE_DICT,
    MAKE_KWARGS,
    MAKE_TUPLE,
    MAKE_SET,
    FORMAT_STR,
    INDEX_GET,
    INDEX_SET,
    SLICE_GET,
    ITER_BEGIN,
    ITER_ITEM,

    // Calls & Closures
    MAKE_CLOSURE,
    CALL_DIRECT,
    CALL_VAL,
    CALL_BUILTIN,
    CALL_METHOD,
    CALL_SUPER,

    // OOP, Enums, Modules
    ATTR_GET,
    ATTR_SET,
    REG_CLASS,
    REG_METHOD,
    REG_FIELD,
    MAKE_ENUM,
    LOAD_STDLIB,

    // Control Flow
    LABEL,
    JMP,
    JMP_IF_FALSE,
    JMP_IF_TRUE,
    RET,

    // Exceptions & Debug
    SET_LINE,
    TRY_ENTER,
    TRY_LEAVE,
    THROW,
    CATCH_CHECK,
    GET_EXC,
    CLEAR_EXC,
    RESTORE_EXC
};

struct IRInst {
    IROp op = IROp::CONST_NUL;
    int dst = -1;
    int a = -1;
    int b = -1;
    int c = -1;
    int64_t immI = 0;
    double immF = 0.0;
    int strIdx = -1;
    int strIdx2 = -1;
    int funcIdx = -1;
    int labelId = -1;
    std::vector<int> regs;
};

struct IRFunc {
    std::string nom;
    std::string nomAffiche;
    std::string fichier;
    int ligneDebut = 1;
    int numRegs = 0;
    int numLabels = 0;
    std::vector<std::string> paramNoms;
    std::unordered_map<int, std::string> regNames; // debug info for DAP
    std::unordered_map<int, bool> regIsCell;       // true if register holds an HxCell
    std::vector<IRInst> code;

    int newReg() { return numRegs++; }
    int newLabel() { return numLabels++; }
    void emit(IRInst inst) { code.push_back(std::move(inst)); }
};

struct IRTestCase {
    std::string nom;
    std::string fichier;
    int ligne = 1;
    int funcIdx = -1;
};

struct IRModule {
    std::vector<std::string> strings;
    std::vector<IRFunc> functions;
    std::vector<IRTestCase> tests;
    int entryFuncIdx = 0;
    int globalCount = 0;
    std::unordered_map<std::string, int> globalNames; // debug info for DAP

    int internString(const std::string& s) {
        for (size_t i = 0; i < strings.size(); ++i) {
            if (strings[i] == s) return static_cast<int>(i);
        }
        strings.push_back(s);
        return static_cast<int>(strings.size() - 1);
    }

    std::string dump() const;
};

} // namespace hexal
