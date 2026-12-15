#pragma once

#include "ir/ir.hpp"
#include "parser/ast.hpp"
#include "sema/modules.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hexal {

class IRBuilder {
public:
    IRModule construire(const std::vector<LoadedModule>& modules);
    IRModule construireProgramme(const Programme& prog);

private:
    struct VarBinding {
        bool isGlobal = false;
        bool isCapture = false;
        bool isCell = false;
        int slot = -1; // reg, globalIdx, or captureIdx
    };

    struct LoopLabels {
        int breakLabel = -1;
        int continueLabel = -1;
    };

    struct FuncSigInfo {
        int funcIdx = -1;
        std::vector<std::string> paramNoms;
        std::vector<ExprPtr> defauts;
        bool estMethode = false;
    };

    struct FuncCtx {
        int funcIdx = -1;
        std::string fichier;
        std::string classeCourante;
        std::vector<std::unordered_map<std::string, VarBinding>> scopes;
        std::vector<LoopLabels> loops;
        std::vector<std::string> captures; // names of captured outer variables
        std::unordered_map<std::string, int> captureMap;
        std::unordered_set<std::string> capturedLocals; // locals in THIS fn captured by inner lambdas -> boxed in HxCell!
        int lastLine = -1;
    };

    IRModule mod_;
    std::vector<FuncCtx> ctxStack_;
    std::unordered_map<std::string, int> globals_;
    std::unordered_map<std::string, FuncSigInfo> topFuncs_;
    std::unordered_map<std::string, std::unordered_map<std::string, int>> moduleExportGlobals_;
    std::unordered_map<std::string, std::vector<std::string>> structFieldOrder_;
    std::unordered_set<std::string> classNames_;
    std::unordered_map<std::string, std::unordered_set<std::string>> enumVariants_;
    std::unordered_map<std::string, std::string> currentModuleAliases_; // module var -> logical mod name
    int lambdaCounter_ = 0;

    IRFunc& curFn() { return mod_.functions[static_cast<size_t>(ctxStack_.back().funcIdx)]; }
    FuncCtx& curCtx() { return ctxStack_.back(); }

    int allocGlobal(const std::string& uniqueName);
    void pushScope();
    void popScope();
    VarBinding* lookupLocal(const std::string& name);
    VarBinding* resolveVar(const std::string& name);
    void setLine(int line);

    void collectCapturedVars(const std::vector<StmtPtr>& stmts, const std::unordered_set<std::string>& localSet,
                             std::unordered_set<std::string>& outCaptured);
    void collectExprIdents(const ExprPtr& e, std::unordered_set<std::string>& idents);
    void collectStmtFreeIdents(const std::vector<StmtPtr>& stmts, std::unordered_set<std::string>& freeOut,
                               std::unordered_set<std::string>& bound);

    void emitStmt(const StmtPtr& s);
    void emitBlock(const std::vector<StmtPtr>& stmts);
    int emitExpr(const ExprPtr& e);
    int emitMemberTarget(const ExprPtr& objExpr);
    static bool estConversionNative(const std::string& name);
    std::vector<int> emitCallArgsWithKwargs(const std::vector<AppelArg>& args);
    void emitStoreVar(const std::string& name, int valReg);
    int emitLoadVar(const std::string& name);
    int emitCompoundOp(AssignOp op, int lhsReg, int rhsReg);

    int compileFunctionBody(const std::string& internalName, const std::string& displayName,
                            const std::string& fichier, int startLine,
                            const std::vector<ParamDecl>& params, const std::vector<StmtPtr>& body,
                            ExprPtr exprBody, bool estMethode, const std::string& classeNom,
                            std::vector<int>& outCaptureRegs, bool estAsynchrone = false);
};

} // namespace hexal
