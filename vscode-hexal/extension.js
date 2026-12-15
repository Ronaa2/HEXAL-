const vscode = require('vscode');
const cp = require('child_process');
const fs = require('fs');
const path = require('path');

const diagnostics = vscode.languages.createDiagnosticCollection('hexal');
let outputChannel = null;
let lspClient = null;
let livePreviewProc = null;
let livePreviewPath = null;

function getChannel() {
  if (!outputChannel) outputChannel = vscode.window.createOutputChannel('HEXAL');
  return outputChannel;
}

function resolveExecutable() {
  const cfg = vscode.workspace.getConfiguration('hexal').get('executable', 'hexal');
  if (cfg && cfg !== 'hexal' && fs.existsSync(cfg)) return cfg;
  const binName = process.platform === 'win32' ? 'hexal.exe' : 'hexal';
  for (const folder of (vscode.workspace.workspaceFolders || [])) {
    const c1 = path.join(folder.uri.fsPath, binName);
    if (fs.existsSync(c1)) return c1;
    const c2 = path.join(folder.uri.fsPath, 'build', 'Release', binName);
    if (fs.existsSync(c2)) return c2;
  }
  const sibling = path.resolve(__dirname, '..', binName);
  if (fs.existsSync(sibling)) return sibling;
  if (process.platform === 'win32') {
    const localApp = process.env.LOCALAPPDATA || '';
    if (localApp) {
      const userInstalled = path.join(localApp, 'Programs', 'HEXAL', 'hexal.exe');
      if (fs.existsSync(userInstalled)) return userInstalled;
    }
  }
  return cfg || binName;
}

// ============================================================================
// Zero-Dependency JSON-RPC LSP Client talking to `hexal lsp`
// ============================================================================
class HexalLspClient {
  constructor(exePath) {
    this.exePath = exePath;
    this.proc = null;
    this.nextId = 1;
    this.pending = new Map();
    this.buffer = Buffer.alloc(0);
    this.ready = false;
  }

  start() {
    if (this.proc) return;
    try {
      this.proc = cp.spawn(this.exePath, ['lsp'], { windowsHide: true });
    } catch (e) {
      getChannel().appendLine(`[LSP] Impossible de démarrer ${this.exePath} lsp : ${e.message}`);
      return;
    }
    this.proc.on('error', err => {
      getChannel().appendLine(`[LSP] Erreur de processus : ${err.message}`);
      this.ready = false;
      this.proc = null;
    });
    this.proc.on('exit', () => {
      this.ready = false;
      this.proc = null;
      for (const [, p] of this.pending) p.resolve(null);
      this.pending.clear();
    });
    this.proc.stdout.on('data', chunk => this._onData(chunk));
    this.proc.stderr.on('data', d => getChannel().appendLine(`[LSP stderr] ${d.toString()}`));

    this.request('initialize', {
      processId: process.pid,
      rootUri: vscode.workspace.workspaceFolders?.[0]?.uri.toString() || null,
      capabilities: {}
    }).then(() => {
      this.ready = true;
      this.notify('initialized', {});
      for (const doc of vscode.workspace.textDocuments) {
        if (doc.languageId === 'hexal') this.didOpen(doc);
      }
    });
  }

  stop() {
    if (!this.proc) return;
    try {
      this.notify('exit', {});
      this.proc.kill();
    } catch (_) {}
    this.proc = null;
    this.ready = false;
  }

  _send(payload) {
    if (!this.proc || !this.proc.stdin.writable) return;
    const body = Buffer.from(JSON.stringify(payload), 'utf8');
    const header = Buffer.from(`Content-Length: ${body.length}\r\n\r\n`, 'ascii');
    this.proc.stdin.write(Buffer.concat([header, body]));
  }

  notify(method, params) {
    this._send({ jsonrpc: '2.0', method, params });
  }

  request(method, params) {
    if (!this.proc) return Promise.resolve(null);
    const id = this.nextId++;
    return new Promise(resolve => {
      const timer = setTimeout(() => {
        if (this.pending.has(id)) {
          this.pending.delete(id);
          resolve(null);
        }
      }, 4000);
      this.pending.set(id, {
        resolve: val => { clearTimeout(timer); resolve(val); }
      });
      this._send({ jsonrpc: '2.0', id, method, params });
    });
  }

  _onData(chunk) {
    this.buffer = Buffer.concat([this.buffer, chunk]);
    while (true) {
      const sep = this.buffer.indexOf('\r\n\r\n');
      if (sep < 0) break;
      const hdr = this.buffer.slice(0, sep).toString('ascii');
      const m = hdr.match(/Content-Length:\s*(\d+)/i);
      if (!m) { this.buffer = this.buffer.slice(sep + 4); continue; }
      const len = Number(m[1]);
      if (this.buffer.length < sep + 4 + len) break;
      const bodyStr = this.buffer.slice(sep + 4, sep + 4 + len).toString('utf8');
      this.buffer = this.buffer.slice(sep + 4 + len);
      try {
        const msg = JSON.parse(bodyStr);
        this._handleMessage(msg);
      } catch (_) {}
    }
  }

  _handleMessage(msg) {
    if (msg.id !== undefined && this.pending.has(msg.id)) {
      const p = this.pending.get(msg.id);
      this.pending.delete(msg.id);
      p.resolve(msg.result ?? null);
      return;
    }
    if (msg.method === 'textDocument/publishDiagnostics' && msg.params) {
      const uri = vscode.Uri.parse(msg.params.uri);
      const list = (msg.params.diagnostics || []).map(d => {
        const r = new vscode.Range(
          d.range.start.line, d.range.start.character,
          d.range.end.line, d.range.end.character
        );
        const sev = d.severity === 1 ? vscode.DiagnosticSeverity.Error
          : d.severity === 2 ? vscode.DiagnosticSeverity.Warning : vscode.DiagnosticSeverity.Information;
        const vd = new vscode.Diagnostic(r, d.message, sev);
        vd.code = d.code;
        vd.source = 'HEXAL';
        return vd;
      });
      diagnostics.set(uri, list);
    }
  }

  didOpen(doc) {
    this.notify('textDocument/didOpen', {
      textDocument: { uri: doc.uri.toString(), languageId: 'hexal', version: doc.version, text: doc.getText() }
    });
  }
  didChange(doc) {
    this.notify('textDocument/didChange', {
      textDocument: { uri: doc.uri.toString(), version: doc.version },
      contentChanges: [{ text: doc.getText() }]
    });
  }
  didSave(doc) {
    this.notify('textDocument/didSave', { textDocument: { uri: doc.uri.toString() } });
  }
  didClose(doc) {
    this.notify('textDocument/didClose', { textDocument: { uri: doc.uri.toString() } });
    diagnostics.delete(doc.uri);
  }
}

function toVsRange(r) {
  return new vscode.Range(r.start.line, r.start.character, r.end.line, r.end.character);
}

function fichierActif() {
  return vscode.window.activeTextEditor?.document;
}

async function executerCommande(args, doc, opts = {}) {
  const cwd = opts.cwd || (doc ? path.dirname(doc.uri.fsPath) : (vscode.workspace.workspaceFolders?.[0]?.uri.fsPath || process.cwd()));
  if (doc && doc.isDirty) await doc.save();
  const exe = resolveExecutable();
  const channel = getChannel();
  channel.clear();
  channel.appendLine(`$ "${exe}" ${args.map(a => a.includes(' ') ? `"${a}"` : a).join(' ')}`);
  channel.show(true);

  return new Promise(resolve => {
    const child = cp.spawn(exe, args, { cwd, windowsHide: true });
    let out = '', err = '';
    child.stdout.on('data', d => { const s = d.toString(); out += s; channel.append(s); });
    child.stderr.on('data', d => { const s = d.toString(); err += s; channel.append(s); });
    child.on('error', e => {
      vscode.window.showErrorMessage(`HEXAL : impossible de lancer '${exe}'. Utilisez 'HEXAL : choisir hexal.exe'. (${e.message})`);
      resolve({ code: -1, out, err });
    });
    child.on('close', code => {
      channel.appendLine(`\n[Terminé avec le code ${code}]`);
      resolve({ code, out, err });
    });
  });
}

function startLsp() {
  if (!vscode.workspace.getConfiguration('hexal').get('lspActif', true)) return;
  if (lspClient) lspClient.stop();
  lspClient = new HexalLspClient(resolveExecutable());
  lspClient.start();
}

function activate(context) {
  context.subscriptions.push(diagnostics);
  startLsp();

  // Document lifecycle -> LSP
  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument(doc => { if (doc.languageId === 'hexal' && lspClient?.ready) lspClient.didOpen(doc); }),
    vscode.workspace.onDidChangeTextDocument(e => { if (e.document.languageId === 'hexal' && lspClient?.ready) lspClient.didChange(e.document); }),
    vscode.workspace.onDidCloseTextDocument(doc => { if (doc.languageId === 'hexal' && lspClient?.ready) lspClient.didClose(doc); }),
    vscode.workspace.onDidSaveTextDocument(doc => {
      if (doc.languageId !== 'hexal') return;
      if (lspClient?.ready) lspClient.didSave(doc);
      else if (vscode.workspace.getConfiguration('hexal').get('verifierApresEnregistrement', true)) {
        executerCommande(['verifier', doc.uri.fsPath], doc);
      }
      if (livePreviewPath && path.resolve(doc.uri.fsPath) === path.resolve(livePreviewPath)) {
        lancerApercuGraphique(doc);
      }
    })
  );

  // HEXAL 2.0 Debug Adapter Protocol (DAP) Factory & Config Provider
  context.subscriptions.push(
    vscode.debug.registerDebugAdapterDescriptorFactory('hexal', {
      createDebugAdapterDescriptor() {
        return new vscode.DebugAdapterExecutable(resolveExecutable(), ['dap']);
      }
    }),
    vscode.debug.registerDebugConfigurationProvider('hexal', {
      resolveDebugConfiguration(folder, config) {
        if (!config.type && !config.request && !config.name) {
          const editor = vscode.window.activeTextEditor;
          if (editor && editor.document.languageId === 'hexal') {
            config.type = 'hexal';
            config.name = 'Déboguer le fichier HEXAL actif';
            config.request = 'launch';
            config.program = editor.document.uri.fsPath;
          }
        }
        return config;
      }
    })
  );

  // LSP-backed Completion Provider
  context.subscriptions.push(vscode.languages.registerCompletionItemProvider('hexal', {
    async provideCompletionItems(document, position) {
      if (!lspClient?.ready) return [];
      const res = await lspClient.request('textDocument/completion', {
        textDocument: { uri: document.uri.toString() },
        position: { line: position.line, character: position.character }
      });
      if (!Array.isArray(res)) return [];
      return res.map(it => {
        const ci = new vscode.CompletionItem(it.label, it.kind || vscode.CompletionItemKind.Text);
        if (it.detail) ci.detail = it.detail;
        if (it.documentation) ci.documentation = new vscode.MarkdownString(it.documentation);
        return ci;
      });
    }
  }, '.', ':'));

  // LSP-backed Hover Provider
  context.subscriptions.push(vscode.languages.registerHoverProvider('hexal', {
    async provideHover(document, position) {
      if (!lspClient?.ready) return null;
      const res = await lspClient.request('textDocument/hover', {
        textDocument: { uri: document.uri.toString() },
        position: { line: position.line, character: position.character }
      });
      if (!res?.contents) return null;
      const md = typeof res.contents === 'string' ? res.contents : (res.contents.value || '');
      return new vscode.Hover(new vscode.MarkdownString(md));
    }
  }));

  // LSP-backed Go to Definition
  context.subscriptions.push(vscode.languages.registerDefinitionProvider('hexal', {
    async provideDefinition(document, position) {
      if (!lspClient?.ready) return null;
      const res = await lspClient.request('textDocument/definition', {
        textDocument: { uri: document.uri.toString() },
        position: { line: position.line, character: position.character }
      });
      if (!res?.uri || !res?.range) return null;
      return new vscode.Location(vscode.Uri.parse(res.uri), toVsRange(res.range));
    }
  }));

  // LSP-backed Find References
  context.subscriptions.push(vscode.languages.registerReferenceProvider('hexal', {
    async provideReferences(document, position) {
      if (!lspClient?.ready) return [];
      const res = await lspClient.request('textDocument/references', {
        textDocument: { uri: document.uri.toString() },
        position: { line: position.line, character: position.character },
        context: { includeDeclaration: true }
      });
      if (!Array.isArray(res)) return [];
      return res.map(l => new vscode.Location(vscode.Uri.parse(l.uri), toVsRange(l.range)));
    }
  }));

  // LSP-backed Rename Symbol
  context.subscriptions.push(vscode.languages.registerRenameProvider('hexal', {
    async provideRenameEdits(document, position, newName) {
      if (!lspClient?.ready) return null;
      const res = await lspClient.request('textDocument/rename', {
        textDocument: { uri: document.uri.toString() },
        position: { line: position.line, character: position.character },
        newName
      });
      if (!res?.changes) return null;
      const edit = new vscode.WorkspaceEdit();
      for (const [uriStr, edits] of Object.entries(res.changes)) {
        const uri = vscode.Uri.parse(uriStr);
        for (const e of edits) edit.replace(uri, toVsRange(e.range), e.newText);
      }
      return edit;
    }
  }));

  // LSP-backed Document Symbols (Outline)
  context.subscriptions.push(vscode.languages.registerDocumentSymbolProvider('hexal', {
    async provideDocumentSymbols(document) {
      if (!lspClient?.ready) return [];
      const res = await lspClient.request('textDocument/documentSymbol', {
        textDocument: { uri: document.uri.toString() }
      });
      if (!Array.isArray(res)) return [];
      return res.map(s => new vscode.DocumentSymbol(
        s.name, s.detail || '', s.kind || vscode.SymbolKind.Variable,
        toVsRange(s.range), toVsRange(s.selectionRange || s.range)
      ));
    }
  }));

  // LSP-backed Document Formatter
  context.subscriptions.push(vscode.languages.registerDocumentFormattingEditProvider('hexal', {
    async provideDocumentFormattingEdits(document) {
      if (!lspClient?.ready) return [];
      const res = await lspClient.request('textDocument/formatting', {
        textDocument: { uri: document.uri.toString() },
        options: { tabSize: 4, insertSpaces: true }
      });
      if (!Array.isArray(res)) return [];
      return res.map(e => vscode.TextEdit.replace(toVsRange(e.range), e.newText));
    }
  }));

  // Commands
  function lancerApercuGraphique(doc) {
    if (livePreviewProc) {
      try { livePreviewProc.kill(); } catch (_) {}
      livePreviewProc = null;
    }
    livePreviewPath = doc.uri.fsPath;
    const exe = resolveExecutable();
    const channel = getChannel();
    channel.appendLine(`[Aperçu Qt 6] Lancement de ${path.basename(livePreviewPath)} (actualisation automatique à chaque enregistrement)`);
    livePreviewProc = cp.spawn(exe, ['lancer', livePreviewPath], { cwd: path.dirname(livePreviewPath) });
    livePreviewProc.stdout.on('data', d => channel.append(d.toString()));
    livePreviewProc.stderr.on('data', d => channel.append(d.toString()));
    livePreviewProc.on('exit', () => { livePreviewProc = null; });
  }

  context.subscriptions.push(
    vscode.commands.registerCommand('hexal.lancerFichier', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      await executerCommande(['lancer', doc.uri.fsPath], doc);
    }),
    vscode.commands.registerCommand('hexal.deboguerFichier', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      if (doc.isDirty) await doc.save();
      await vscode.debug.startDebugging(vscode.workspace.workspaceFolders?.[0], {
        type: 'hexal',
        name: 'Déboguer ' + path.basename(doc.uri.fsPath),
        request: 'launch',
        program: doc.uri.fsPath,
        stopOnEntry: false
      });
    }),
    vscode.commands.registerCommand('hexal.apercuGraphique', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      if (doc.isDirty) await doc.save();
      lancerApercuGraphique(doc);
    }),
    vscode.commands.registerCommand('hexal.lancerTerminal', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      if (doc.isDirty) await doc.save();
      const exe = resolveExecutable();
      const exeDir = fs.existsSync(exe) ? path.dirname(exe) : '';
      const termEnv = exeDir
        ? { PATH: exeDir + path.delimiter + (process.env.PATH || ''), HEXAL_HOME: exeDir }
        : undefined;
      const term = vscode.window.createTerminal({ name: 'HEXAL', env: termEnv });
      term.show();
      term.sendText(`& "${exe}" lancer "${doc.uri.fsPath}"`);
    }),
    vscode.commands.registerCommand('hexal.verifierFichier', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      await executerCommande(['verifier', doc.uri.fsPath], doc);
    }),
    vscode.commands.registerCommand('hexal.compilerFichier', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      const mode = vscode.workspace.getConfiguration('hexal').get('modeCompilation', 'release');
      const r = await executerCommande(['compiler', doc.uri.fsPath, `--${mode}`], doc);
      if (r.code === 0) vscode.window.showInformationMessage('Exécutable natif HEXAL généré avec succès !');
    }),
    vscode.commands.registerCommand('hexal.construireProjet', async () => {
      const ws = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
      if (!ws) { vscode.window.showWarningMessage('Ouvrez un dossier de projet contenant hexal.toml.'); return; }
      const r = await executerCommande(['construire'], null, { cwd: ws });
      if (r.code === 0) vscode.window.showInformationMessage('Projet HEXAL construit dans dist/ !');
    }),
    vscode.commands.registerCommand('hexal.publierProjet', async () => {
      const ws = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
      if (!ws) { vscode.window.showWarningMessage('Ouvrez un dossier de projet contenant hexal.toml.'); return; }
      const r = await executerCommande(['publier'], null, { cwd: ws });
      if (r.code === 0) vscode.window.showInformationMessage('Application HEXAL empaquetée dans dist/ !');
    }),
    vscode.commands.registerCommand('hexal.nettoyerProjet', async () => {
      const ws = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
      if (!ws) { vscode.window.showWarningMessage('Ouvrez un dossier de projet.'); return; }
      await executerCommande(['nettoyer'], null, { cwd: ws });
    }),
    vscode.commands.registerCommand('hexal.nouveauProjet', async () => {
      const nom = await vscode.window.showInputBox({ prompt: 'Nom du nouveau projet HEXAL 3.0', placeHolder: 'MonApplication' });
      if (!nom) return;
      const modelePick = await vscode.window.showQuickPick([
        { label: 'widgets', description: 'Application graphique de bureau Qt 6 Widgets' },
        { label: 'quick', description: 'Application graphique moderne Qt Quick / QML' },
        { label: 'console', description: 'Application console native autonome' },
        { label: 'bibliotheque', description: 'Bibliothèque réutilisable HEXAL' },
        { label: 'api', description: 'Client API HTTP/JSON asynchrone' },
        { label: 'serveur', description: 'Serveur REST / JSON natif' },
        { label: 'multiplateforme', description: 'Application multiplateforme Windows/Linux/macOS' }
      ], { placeHolder: 'Choisissez le modèle de projet HEXAL 3.0' });
      if (!modelePick) return;
      const folder = await vscode.window.showOpenDialog({ canSelectFolders: true, canSelectFiles: false, openLabel: 'Créer ici' });
      if (!folder?.[0]) return;
      const r = await executerCommande(['nouveau', nom, '--modele', modelePick.label], null, { cwd: folder[0].fsPath });
      if (r.code === 0) {
        const projUri = vscode.Uri.file(path.join(folder[0].fsPath, nom));
        vscode.commands.executeCommand('vscode.openFolder', projUri, false);
      }
    }),
    vscode.commands.registerCommand('hexal.diagnostic', async () => {
      const ws = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
      await executerCommande(['diagnostic'], null, { cwd: ws });
    }),
    vscode.commands.registerCommand('hexal.securite', async () => {
      const ws = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
      const doc = fichierActif();
      const target = (doc && doc.languageId === 'hexal') ? doc.uri.fsPath : (ws || '.');
      await executerCommande(['securite', 'analyser', target], doc, { cwd: ws });
    }),
    vscode.commands.registerCommand('hexal.corriger', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      const lang = vscode.workspace.getConfiguration('hexal').get('langueDiagnostics', 'fr');
      const r = await executerCommande(['corriger', doc.uri.fsPath, '--langue', lang], doc);
      if (r.out.includes('Correction(s) disponible(s)') || r.out.includes('Correction proposée')) {
        const choix = await vscode.window.showInformationMessage(
          'Des corrections sûres sont proposées dans le panneau HEXAL. Les appliquer maintenant ?',
          'Appliquer', 'Annuler'
        );
        if (choix === 'Appliquer') {
          await executerCommande(['corriger', doc.uri.fsPath, '--appliquer', '--langue', lang], doc);
        }
      }
    }),
    vscode.commands.registerCommand('hexal.executerTests', async () => {
      const ws = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
      const doc = fichierActif();
      const target = (doc && doc.languageId === 'hexal') ? doc.uri.fsPath : (ws ? path.join(ws, 'tests') : 'tests');
      await executerCommande(['tester', target], doc, { cwd: ws });
    }),
    vscode.commands.registerCommand('hexal.inspecterIR', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      await executerCommande(['compiler', doc.uri.fsPath, '--emettre-ir', '--emettre-asm'], doc);
    }),
    vscode.commands.registerCommand('hexal.formaterFichier', async () => {
      const doc = fichierActif();
      if (!doc || doc.languageId !== 'hexal') { vscode.window.showWarningMessage('Ouvrez d’abord un fichier .hex.'); return; }
      await executerCommande(['formater', doc.uri.fsPath], doc);
    }),
    vscode.commands.registerCommand('hexal.choisirMoteur', async () => {
      const pick = await vscode.window.showOpenDialog({
        canSelectFiles: true, canSelectMany: false,
        filters: process.platform === 'win32' ? { 'Exécutable HEXAL': ['exe'] } : undefined
      });
      if (pick?.[0]) {
        await vscode.workspace.getConfiguration('hexal').update('executable', pick[0].fsPath, vscode.ConfigurationTarget.Global);
        startLsp();
        vscode.window.showInformationMessage(`Moteur HEXAL configuré : ${pick[0].fsPath}`);
      }
    }),
    vscode.commands.registerCommand('hexal.redemarrerLSP', () => {
      startLsp();
      vscode.window.showInformationMessage('Serveur de langage HEXAL LSP redémarré.');
    })
  );
}

function deactivate() {
  if (livePreviewProc) { try { livePreviewProc.kill(); } catch (_) {} livePreviewProc = null; }
  if (lspClient) lspClient.stop();
  diagnostics.dispose();
  if (outputChannel) outputChannel.dispose();
}

module.exports = { activate, deactivate };
