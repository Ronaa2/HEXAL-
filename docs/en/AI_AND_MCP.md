# HEXAL 3.0.2 — AI-Native Tooling & Official MCP Server

HEXAL 3.0.2 is engineered so AI agents can inspect, analyze, compile, test, and fix HEXAL projects reliably without guessing APIs.

## Machine-Readable CLI Outputs (`schema_version: "3.0.2"`)

```powershell
hexal analyser main.hex --format json
hexal ast main.hex --format json
hexal types main.hex --format json
hexal diagnostics main.hex --format json --langue en
hexal documentation --format json
hexal securite analyser . --format json
```

## Official MCP Server (`hexal mcp`)

Start the stdio JSON-RPC 2.0 MCP server (`2024-11-05`):

```powershell
hexal mcp --racine /path/to/project [--lecture-seule] [--sans-execution] [--timeout 15]
```

### Exposed MCP Tools (10)
`hexal_project_inspect`, `hexal_compile`, `hexal_run`, `hexal_test`, `hexal_analyze`, `hexal_get_diagnostics`, `hexal_get_documentation`, `hexal_list_modules`, `hexal_inspect_function`, `hexal_create_project`.

### Security Controls
- Strict workspace confinement (`--racine`): rejects `..` traversal or external paths (`-32001`).
- Read-only enforcement (`--lecture-seule`): denies compile and project creation.
- Execution enforcement (`--sans-execution`): denies running programs or tests.

See [docs/ai/INTEGRATIONS_IA.md](../ai/INTEGRATIONS_IA.md) for ready-to-paste configs for Claude, Gemini, GitHub Copilot, and ChatGPT/OpenAI Agents.
