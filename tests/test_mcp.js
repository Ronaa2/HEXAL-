// Suite de tests automatisés bout-en-bout pour le serveur MCP officiel HEXAL 3.1.0 (`hexal mcp`)
const { spawn } = require('child_process');
const path = require('path');
const assert = require('assert');

const repoRoot = path.resolve(__dirname, '..');
const hexalBin = process.argv[2] || path.join(repoRoot, process.platform === 'win32' ? 'hexal.exe' : 'hexal');

function runMcpSession(extraArgs, requests) {
  return new Promise((resolve, reject) => {
    const proc = spawn(hexalBin, ['mcp', ...extraArgs], { cwd: repoRoot, stdio: ['pipe', 'pipe', 'pipe'] });
    let stdout = '';
    let stderr = '';
    proc.stdout.on('data', d => { stdout += d.toString('utf8'); });
    proc.stderr.on('data', d => { stderr += d.toString('utf8'); });
    proc.on('error', reject);
    proc.on('close', code => {
      const lines = stdout.split(/\r?\n/).filter(l => l.trim().startsWith('{'));
      const msgs = lines.map(l => JSON.parse(l));
      resolve({ code, msgs, stderr });
    });
    for (const r of requests) {
      proc.stdin.write(JSON.stringify(r) + '\n');
    }
    proc.stdin.end();
  });
}

(async () => {
  // 1. Standard session: initialize, tools/list, resources/list, resources/read, tools/call
  const r1 = await runMcpSession(['--racine', repoRoot], [
    { jsonrpc: '2.0', id: 1, method: 'initialize', params: { protocolVersion: '2024-11-05', capabilities: {}, clientInfo: { name: 'test-mcp', version: '1.0' } } },
    { jsonrpc: '2.0', method: 'notifications/initialized' },
    { jsonrpc: '2.0', id: 2, method: 'tools/list', params: {} },
    { jsonrpc: '2.0', id: 3, method: 'resources/list', params: {} },
    { jsonrpc: '2.0', id: 4, method: 'tools/call', params: { name: 'hexal_list_modules', arguments: {} } },
    { jsonrpc: '2.0', id: 5, method: 'tools/call', params: { name: 'hexal_get_diagnostics', arguments: { fichier: 'tests/negatifs/err_typo_suggestion.hex', langue: 'fr' } } },
    { jsonrpc: '2.0', id: 6, method: 'tools/call', params: { name: 'hexal_analyze', arguments: { fichier: 'exemples/bonjour.hex' } } },
    { jsonrpc: '2.0', id: 7, method: 'tools/call', params: { name: 'hexal_inspect_function', arguments: { module: 'auth', nom: 'jwt_creer' } } },
    { jsonrpc: '2.0', id: 8, method: 'tools/call', params: { name: 'hexal_project_inspect', arguments: { dossier: 'applications/hexal_3d_studio' } } },
    { jsonrpc: '2.0', id: 9, method: 'resources/read', params: { uri: 'hexal://context' } },
    // Path traversal attack outside --racine MUST be blocked!
    { jsonrpc: '2.0', id: 10, method: 'tools/call', params: { name: 'hexal_get_diagnostics', arguments: { fichier: '../../Windows/System32/drivers/etc/hosts' } } }
  ]);

  const expectedVer = require('fs').readFileSync(path.join(repoRoot, 'VERSION'), 'utf8').trim();
  const byId = Object.fromEntries(r1.msgs.filter(m => m.id !== undefined).map(m => [m.id, m]));
  assert.strictEqual(byId[1].result.serverInfo.name, 'hexal-mcp');
  assert.strictEqual(byId[1].result.serverInfo.version, expectedVer);
  assert.strictEqual(byId[2].result.tools.length, 10, '10 outils MCP attendus');
  assert.strictEqual(byId[3].result.resources.length, 3, '3 ressources MCP attendues');

  const modsPayload = JSON.parse(byId[4].result.content[0].text);
  assert.strictEqual(modsPayload.total, 31, '31 modules standard attendus');

  const diagPayload = JSON.parse(byId[5].result.content[0].text);
  assert.ok(diagPayload.nb_erreurs >= 1, 'Expected typo diagnostic');
  assert.ok(JSON.stringify(diagPayload).includes('résultat'), 'Expected smart accent suggestion résultat');

  const analyzePayload = JSON.parse(byId[6].result.content[0].text);
  assert.strictEqual(analyzePayload.schema_version, expectedVer);
  assert.ok(analyzePayload.ast && analyzePayload.types && analyzePayload.securite, 'Charge utile complète attendue');

  const fnPayload = JSON.parse(byId[7].result.content[0].text);
  assert.ok(JSON.stringify(fnPayload).includes('jwt_creer'), 'Inspect function jwt_creer expected');

  const projPayload = JSON.parse(byId[8].result.content[0].text);
  assert.ok(JSON.stringify(projPayload).includes('HEXAL_3D_Studio'), 'Project inspect expected HEXAL_3D_Studio');

  assert.ok(byId[9].result.contents[0].text.includes('HEXAL'), 'Ressource hexal://context attendue');

  // Verify security confinement blocked traversal
  const travResp = byId[10];
  assert.ok(travResp.error || travResp.result?.isError, 'Path traversal outside --racine MUST be rejected!');

  // 2. Security permission enforcement: --lecture-seule and --sans-execution
  const r2 = await runMcpSession(['--racine', repoRoot, '--lecture-seule', '--sans-execution'], [
    { jsonrpc: '2.0', id: 1, method: 'initialize', params: { protocolVersion: '2024-11-05', capabilities: {}, clientInfo: { name: 'sec', version: '1.0' } } },
    { jsonrpc: '2.0', id: 2, method: 'tools/call', params: { name: 'hexal_create_project', arguments: { nom: 'Interdit', dossier: '.' } } },
    { jsonrpc: '2.0', id: 3, method: 'tools/call', params: { name: 'hexal_run', arguments: { fichier: 'exemples/bonjour.hex' } } }
  ]);
  const byId2 = Object.fromEntries(r2.msgs.filter(m => m.id !== undefined).map(m => [m.id, m]));
  assert.ok(byId2[2].error || byId2[2].result?.isError, '--lecture-seule MUST block hexal_create_project');
  assert.ok(byId2[3].error || byId2[3].result?.isError, '--sans-execution MUST block hexal_run');

  console.log('MCP_SERVER_3_1_OK (10 outils, 3 ressources, 31 modules, confinement --racine, --lecture-seule, --sans-execution)');
})().catch(err => {
  console.error('ECHEC TEST MCP:', err);
  process.exit(1);
});
