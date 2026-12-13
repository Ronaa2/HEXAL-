#pragma once

#include "ai/security_analyzer.hpp"
#include "common/diagnostic.hpp"
#include "ir/ir.hpp"
#include "parser/ast.hpp"
#include "sema/modules.hpp"
#include "sema/sema.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace hexal {

// Versioned machine-readable JSON exporters for AI agents, tooling, and MCP.
std::string exporterAstJson(const Programme& prog);
std::string exporterIrJson(const IRModule& ir);
std::string exporterTypesJson(const SemaResult& sema);
std::string exporterDiagnosticsJson(const DiagnosticList& diags,
                                    const std::unordered_map<std::string, std::string>& sources,
                                    DiagLang lang = getDiagLang());
std::string exporterAnalyseCompleteJson(const std::vector<LoadedModule>& mods,
                                        const SemaResult& sema,
                                        const SecurityReport& sec,
                                        const std::unordered_map<std::string, std::string>& sources,
                                        DiagLang lang = getDiagLang());
std::string exporterDocumentationJson(const std::string& filterModule = "");

} // namespace hexal
