# Intégrer HEXAL 3.0.2 avec les Assistants IA

HEXAL 3.0.2 est indépendant de tout fournisseur IA. Il fonctionne avec tout assistant compatible **MCP** ou **CLI JSON**.

---

## 1. Claude Desktop / Claude Code (MCP natif)

Ajoutez dans `claude_desktop_config.json` (ou `.mcp.json` à la racine du projet) :

```json
{
  "mcpServers": {
    "hexal": {
      "command": "hexal",
      "args": ["mcp", "--racine", "${workspaceFolder}"]
    }
  }
}
```

Mode audit strict (sans écriture ni exécution) :

```json
{
  "mcpServers": {
    "hexal-audit": {
      "command": "hexal",
      "args": ["mcp", "--racine", "${workspaceFolder}", "--lecture-seule", "--sans-execution"]
    }
  }
}
```

---

## 2. Gemini CLI / Google Antigravity

Ajoutez dans la configuration des serveurs MCP :

```json
{
  "mcpServers": {
    "hexal": {
      "command": "hexal",
      "args": ["mcp", "--racine", "."]
    }
  }
}
```

Vous pouvez également fournir `docs/ai/HEXAL_AI_CONTEXT.md` comme fichier de contexte système au démarrage d'une session.

---

## 3. GitHub Copilot (VS Code)

Dans `.vscode/mcp.json` du projet :

```json
{
  "servers": {
    "hexal": {
      "type": "stdio",
      "command": "hexal",
      "args": ["mcp", "--racine", "${workspaceFolder}"]
    }
  }
}
```

Et dans `.github/copilot-instructions.md`, référencez `docs/ai/HEXAL_AI_CONTEXT.md` et demandez à Copilot de vérifier le code via `hexal diagnostics <fichier> --format json` et `hexal securite analyser`.

---

## 4. ChatGPT / OpenAI Agents / Autres Clients

- Pour les agents compatibles MCP (OpenAI Agents SDK, Cursor, Windsurf, Cline) : pointez vers `hexal mcp --racine <projet>`.
- Pour les workflows sans MCP : utilisez les sorties JSON structurées de la CLI :
  - `hexal documentation --format json`
  - `hexal analyser main.hex --format json`
  - `hexal diagnostics main.hex --format json --langue en` (ou `fr`, `es`, `de`)
  - `hexal securite analyser . --format json`
- Et côté programme HEXAL, utilisez `importer ia` (`ia.construire_requete_openai`, `ia.construire_requete_gemini`, `ia.construire_requete_anthropic`, `ia.appeler_openai`, `ia.appeler_gemini`, `ia.appeler_ollama`, `ia.analyser_flux_sse`).
