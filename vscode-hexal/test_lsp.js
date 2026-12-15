// Automated integration test for HEXAL 1.0.0 LSP server & VS Code extension files
const cp = require('child_process');
const fs = require('fs');
const path = require('path');
const assert = require('assert');

const root = path.resolve(__dirname, '..');
const hexalExe = path.join(root, process.platform === 'win32' ? 'hexal.exe' : 'hexal');

// 1. Validate extension manifests & JSON files
console.log('[1/4] Validation des fichiers de l’extension VS Code...');
const pkg = JSON.parse(fs.readFileSync(path.join(__dirname, 'package.json'), 'utf8'));
const expectedVer = fs.readFileSync(path.join(root, 'VERSION'), 'utf8').trim();
assert.strictEqual(pkg.version, expectedVer);
assert.ok(pkg.contributes.commands.length >= 17);
assert.ok(Array.isArray(pkg.contributes.debuggers) && pkg.contributes.debuggers[0].type === 'hexal');
JSON.parse(fs.readFileSync(path.join(__dirname, 'syntaxes', 'hexal.tmLanguage.json'), 'utf8'));
JSON.parse(fs.readFileSync(path.join(__dirname, 'snippets', 'hexal.json'), 'utf8'));
JSON.parse(fs.readFileSync(path.join(__dirname, 'language-configuration.json'), 'utf8'));
// Syntax-check extension.js via Node vm without requiring vscode module
new Function('require', 'module', 'exports', fs.readFileSync(path.join(__dirname, 'extension.js'), 'utf8'));
console.log('  OK : package.json, grammaire, snippets, config et extension.js valides.');

// 2. Spawn `hexal lsp` and run full JSON-RPC protocol suite
console.log('[2/4] Démarrage du serveur LSP natif (`hexal lsp`)...');
const proc = cp.spawn(hexalExe, ['lsp'], { windowsHide: true });
let buf = Buffer.alloc(0);
const pending = new Map();
const diagnosticsEvents = [];
let nextId = 1;

function send(msg) {
  const body = Buffer.from(JSON.stringify(msg), 'utf8');
  const hdr = Buffer.from(`Content-Length: ${body.length}\r\n\r\n`, 'ascii');
  proc.stdin.write(Buffer.concat([hdr, body]));
}

function request(method, params) {
  const id = nextId++;
  return new Promise((resolve, reject) => {
    const t = setTimeout(() => reject(new Error(`Timeout LSP pour ${method}`)), 5000);
    pending.set(id, val => { clearTimeout(t); resolve(val); });
    send({ jsonrpc: '2.0', id, method, params });
  });
}

proc.stdout.on('data', chunk => {
  buf = Buffer.concat([buf, chunk]);
  while (true) {
    const sep = buf.indexOf('\r\n\r\n');
    if (sep < 0) break;
    const hdr = buf.slice(0, sep).toString('ascii');
    const m = hdr.match(/Content-Length:\s*(\d+)/i);
    if (!m) break;
    const len = Number(m[1]);
    if (buf.length < sep + 4 + len) break;
    const msg = JSON.parse(buf.slice(sep + 4, sep + 4 + len).toString('utf8'));
    buf = buf.slice(sep + 4 + len);
    if (msg.id !== undefined && pending.has(msg.id)) {
      const fn = pending.get(msg.id);
      pending.delete(msg.id);
      fn(msg.result);
    } else if (msg.method === 'textDocument/publishDiagnostics') {
      diagnosticsEvents.push(msg.params);
    }
  }
});

(async () => {
  const initRes = await request('initialize', { processId: process.pid, rootUri: null, capabilities: {} });
  assert.strictEqual(initRes.serverInfo.name, 'hexal-lsp');
  assert.strictEqual(initRes.capabilities.hoverProvider, true);
  assert.strictEqual(initRes.capabilities.definitionProvider, true);
  assert.strictEqual(initRes.capabilities.renameProvider, true);
  send({ jsonrpc: '2.0', method: 'initialized', params: {} });

  const uri = 'file:///C:/test_lsp_demo.hex';
  const validCode = [
    'importer math',
    'variable age: entier = 20',
    'fonction doubler(x: entier) -> entier',
    '    retourner x * 2',
    'fin',
    'afficher(doubler(age), math.racine(16))'
  ].join('\n');

  console.log('[3/4] Test didOpen, completion, hover, definition, references, rename, formatting...');
  send({ jsonrpc: '2.0', method: 'textDocument/didOpen', params: {
    textDocument: { uri, languageId: 'hexal', version: 1, text: validCode }
  }});

  // Wait briefly for publishDiagnostics
  await new Promise(r => setTimeout(r, 150));
  assert.ok(diagnosticsEvents.length >= 1, 'Diagnostics initiaux attendus');
  assert.strictEqual(diagnosticsEvents[diagnosticsEvents.length - 1].diagnostics.length, 0, 'Aucune erreur attendue sur code valide');

  // Completion after `math.`
  const compMath = await request('textDocument/completion', {
    textDocument: { uri },
    position: { line: 5, character: 28 } // right after `math.`
  });
  assert.ok(compMath.some(c => c.label === 'racine'), 'Completion math.racine attendue');
  assert.ok(compMath.some(c => c.label === 'PI'), 'Completion math.PI attendue');

  // Completion on HEXAL 2.0 Qt 6 module `interface.`
  const uriGui = 'file:///C:/test_lsp_gui.hex';
  send({ jsonrpc: '2.0', method: 'textDocument/didOpen', params: {
    textDocument: { uri: uriGui, languageId: 'hexal', version: 1, text: 'importer interface\ninterface.\n' }
  }});
  await new Promise(r => setTimeout(r, 80));
  const compGui = await request('textDocument/completion', {
    textDocument: { uri: uriGui },
    position: { line: 1, character: 10 }
  });
  assert.ok(compGui.some(c => c.label === 'creer_fenetre'), 'Completion interface.creer_fenetre attendue');
  assert.ok(compGui.some(c => c.label === 'creer_vue_qml'), 'Completion interface.creer_vue_qml attendue');

  // Completion on HEXAL 3.0 3D module `graphique3d.`
  const uri3d = 'file:///C:/test_lsp_3d.hex';
  send({ jsonrpc: '2.0', method: 'textDocument/didOpen', params: {
    textDocument: { uri: uri3d, languageId: 'hexal', version: 1, text: 'importer graphique3d\ngraphique3d.\n' }
  }});
  await new Promise(r => setTimeout(r, 80));
  const comp3d = await request('textDocument/completion', {
    textDocument: { uri: uri3d },
    position: { line: 1, character: 12 }
  });
  assert.ok(comp3d.some(c => c.label === 'creer_scene'), 'Completion graphique3d.creer_scene attendue');

  // Hover on `doubler`
  const hover = await request('textDocument/hover', {
    textDocument: { uri },
    position: { line: 5, character: 12 }
  });
  assert.ok(hover && hover.contents && hover.contents.value.includes('entier'), 'Hover sur doubler doit montrer le type entier');

  // Go to definition on `doubler`
  const def = await request('textDocument/definition', {
    textDocument: { uri },
    position: { line: 5, character: 12 }
  });
  assert.ok(def && def.range && def.range.start.line === 2, 'Définition de doubler doit pointer sur la ligne 3 (index 2)');

  // References on `age`
  const refs = await request('textDocument/references', {
    textDocument: { uri },
    position: { line: 1, character: 10 },
    context: { includeDeclaration: true }
  });
  assert.ok(Array.isArray(refs) && refs.length >= 2, 'References de age >= 2 attendues');

  // Rename `age` -> `annees`
  const rename = await request('textDocument/rename', {
    textDocument: { uri },
    position: { line: 1, character: 10 },
    newName: 'annees'
  });
  assert.ok(rename && rename.changes && rename.changes[uri].length === 2, 'Rename doit modifier les 2 occurrences de age');

  // Document symbols
  const syms = await request('textDocument/documentSymbol', { textDocument: { uri } });
  assert.ok(syms.some(s => s.name === 'doubler'), 'DocumentSymbol doit contenir doubler');

  // Formatting
  const fmt = await request('textDocument/formatting', { textDocument: { uri }, options: { tabSize: 4, insertSpaces: true } });
  assert.ok(Array.isArray(fmt) && fmt.length === 1);

  // Test live error diagnostics on broken code
  console.log('[4/4] Test diagnostics temps réel sur erreur de type...');
  send({ jsonrpc: '2.0', method: 'textDocument/didChange', params: {
    textDocument: { uri, version: 2 },
    contentChanges: [{ text: 'variable x: entier = "bonjour"\n' }]
  }});
  await new Promise(r => setTimeout(r, 150));
  const lastDiags = diagnosticsEvents[diagnosticsEvents.length - 1].diagnostics;
  assert.ok(lastDiags.length >= 1, 'Erreur de type temps réel attendue');
  assert.strictEqual(lastDiags[0].code, 'E3003');

  await request('shutdown', null);
  send({ jsonrpc: '2.0', method: 'exit', params: null });
  console.log('TOUS LES TESTS LSP & EXTENSION VS CODE ONT RÉUSSI !');
  process.exit(0);
})().catch(err => {
  console.error('ÉCHEC TEST LSP :', err);
  proc.kill();
  process.exit(1);
});
