#pragma once

#include <filesystem>
#include <string>

namespace hexal {

struct McpPermissions {
    std::filesystem::path racine;     // Workspace root confinement (default: current_path)
    bool lectureSeule = false;        // Blocks hexal_create_project & hexal_compile writes
    bool autoriserExecution = true;   // Gates hexal_run & hexal_test
    int timeoutMs = 15000;            // Max execution timeout for child processes
};

// Runs the official HEXAL 3.0.0 Model Context Protocol (MCP 2024-11-05) stdio JSON-RPC 2.0 server.
int runMcpServer(const McpPermissions& perms, const std::filesystem::path& hexalExePath);

} // namespace hexal
