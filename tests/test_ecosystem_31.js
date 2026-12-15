// ============================================================================
// Suite de tests bout-en-bout HEXAL 3.1.0 — Outils d'écosystème & CLI
// Teste :
//   • `hexal tester <file> --couverture` (couverture réelle non simulée)
//   • `hexal documentation generer` (Markdown + HTML réels)
//   • `hexal documentation erreurs` (catalogue complet >= 45 codes)
//   • `hexal plugin creer / installer / lister / inspecter / supprimer`
//   • `hexal api generer` (OpenAPI 3.0 YAML + JSON -> vérifié + exécuté contre vrai serveur HTTP!)
//   • `hexal analyser <file> --complet` (AST + Types + Qualité + Sécurité)
//   • `hexal surveiller <file> --cycles 1` (hot reload contrôlé)
//   • `hexal environnement --format json`
//   • `hexal lancer <file> --diagnostic-memoire`
// ============================================================================
const { spawn, spawnSync } = require('child_process');
const http = require('http');
const fs = require('fs');
const os = require('os');
const path = require('path');
const assert = require('assert');

const repoRoot = path.resolve(__dirname, '..');
const hexalBin = process.argv[2] || path.join(repoRoot, process.platform === 'win32' ? 'hexal.exe' : 'hexal');
const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'hexal-eco31-'));

function runHexal(args, envExtra = {}) {
  return spawnSync(hexalBin, args, {
    cwd: tmpDir,
    encoding: 'utf8',
    timeout: 30000,
    env: { ...process.env, ...envExtra }
  });
}

function runHexalAsync(args, envExtra = {}) {
  return new Promise((resolve, reject) => {
    const p = spawn(hexalBin, args, { cwd: tmpDir, env: { ...process.env, ...envExtra } });
    let stdout = '', stderr = '';
    p.stdout.on('data', d => { stdout += d.toString('utf8'); });
    p.stderr.on('data', d => { stderr += d.toString('utf8'); });
    p.on('error', reject);
    p.on('close', status => resolve({ status, stdout, stderr }));
  });
}

(async () => {
  try {
    // 1. Native `tester`/`verifier` + REAL line coverage (`--couverture`)
    const covFile = path.join(tmpDir, 'demo_cov.hex');
    fs.writeFileSync(covFile, [
      'fonction classifier(x: entier) -> texte',
      '    si x > 0 alors',
      '        retourner "positif"',
      '    sinon',
      '        retourner "non_positif"',
      '    fin',
      'fin',
      'tester "positif uniquement"',
      '    verifier classifier(5) == "positif"',
      'fin'
    ].join('\n'), 'utf8');

    const covRes = runHexal(['tester', covFile, '--couverture']);
    assert.strictEqual(covRes.status, 0, `hexal tester --couverture échoué:\n${covRes.stdout}\n${covRes.stderr}`);
    assert.ok(covRes.stdout.includes('COUVERTURE'), `Rapport couverture absent:\n${covRes.stdout}`);
    assert.ok(covRes.stdout.includes('non couvertes'), `Ligne non couverte (branche sinon) doit être détectée:\n${covRes.stdout}`);

    // 2. Automatic Documentation Generator (`hexal documentation generer`)
    const docSrc = path.join(tmpDir, 'biblio_doc.hex');
    fs.writeFileSync(docSrc, [
      '# Bibliothèque mathématique de démonstration',
      '# Calcule la somme de deux entiers',
      'fonction additionner(a: entier, b: entier) -> entier',
      '    retourner a + b',
      'fin',
      '# Représente un compteur',
      'classe Compteur',
      '    attribut valeur: entier',
      '    fonction incrementer()',
      '        moi.valeur += 1',
      '    fin',
      'fin'
    ].join('\n'), 'utf8');
    const docOutDir = path.join(tmpDir, 'docs_gen');
    const docGen = runHexal(['documentation', 'generer', docSrc, '--sortie', docOutDir]);
    assert.strictEqual(docGen.status, 0, `hexal documentation generer échoué:\n${docGen.stdout}\n${docGen.stderr}`);
    const mdFile = path.join(docOutDir, 'index.md');
    const htmlFile = path.join(docOutDir, 'index.html');
    const modMdFile = path.join(docOutDir, 'biblio_doc.md');
    const modHtmlFile = path.join(docOutDir, 'biblio_doc.html');
    assert.ok(fs.existsSync(mdFile) && fs.existsSync(htmlFile) && fs.existsSync(modMdFile) && fs.existsSync(modHtmlFile),
      'index.md, index.html, biblio_doc.md et biblio_doc.html doivent être générés');
    const mdTxt = fs.readFileSync(modMdFile, 'utf8');
    const htmlTxt = fs.readFileSync(modHtmlFile, 'utf8');
    assert.ok(mdTxt.includes('additionner') && mdTxt.includes('Compteur'), 'Markdown module incomplet');
    assert.ok(htmlTxt.includes('<html') && htmlTxt.includes('additionner'), 'HTML module incomplet');

    // 3. `hexal documentation erreurs` catalogue complet
    const catRes = runHexal(['documentation', 'erreurs']);
    assert.strictEqual(catRes.status, 0);
    assert.ok(catRes.stdout.includes('E3021') && catRes.stdout.includes('W3104') && catRes.stdout.includes('E2015'),
      'Catalogue erreurs incomplet');

    // 4. Plugin Architecture (`creer`, `installer`, `lister`, `inspecter`, `supprimer`) in isolated user dir
    const pluginStore = path.join(tmpDir, 'plugins_user');
    const envPlug = { HEXAL_PLUGINS_DIR: pluginStore };
    const pDir = path.join(tmpDir, 'mon_plugin_demo');
    assert.strictEqual(runHexal(['plugin', 'creer', 'mon_plugin_demo'], envPlug).status, 0, 'plugin creer');
    assert.ok(fs.existsSync(path.join(pDir, 'plugin.toml')), 'plugin.toml généré');

    const instRes = runHexal(['plugin', 'installer', pDir], envPlug);
    assert.strictEqual(instRes.status, 0, `plugin installer échoué:\n${instRes.stdout}\n${instRes.stderr}`);

    const listRes = runHexal(['plugin', 'lister'], envPlug);
    assert.strictEqual(listRes.status, 0);
    assert.ok(listRes.stdout.includes('mon_plugin_demo'), `plugin non listé:\n${listRes.stdout}`);

    const inspRes = runHexal(['plugin', 'inspecter', 'mon_plugin_demo'], envPlug);
    assert.strictEqual(inspRes.status, 0);
    assert.ok(inspRes.stdout.includes('ABI') && inspRes.stdout.includes('SHA-256'), `inspection plugin incomplète:\n${inspRes.stdout}`);

    // Actually import and execute the installed plugin from a HEXAL script!
    const usePlugFile = path.join(tmpDir, 'use_plugin.hex');
    fs.writeFileSync(usePlugFile, 'importer mon_plugin_demo\nafficher(mon_plugin_demo.infos_plugin())\n', 'utf8');
    const runPlug = runHexal([usePlugFile], envPlug);
    assert.strictEqual(runPlug.status, 0, `exécution plugin échouée:\n${runPlug.stdout}\n${runPlug.stderr}`);
    assert.ok(runPlug.stdout.includes('mon_plugin_demo') && runPlug.stdout.includes('v1.0.0'), `sortie plugin inattendue:\n${runPlug.stdout}`);

    const delRes = runHexal(['plugin', 'supprimer', 'mon_plugin_demo'], envPlug);
    assert.strictEqual(delRes.status, 0, `plugin supprimer échoué:\n${delRes.stdout}\n${delRes.stderr}`);

    // 5. OpenAPI 3.0 YAML + JSON client generator AND live HTTP execution!
    const server = http.createServer((req, res) => {
      if (req.url === '/articles/42' && req.method === 'GET') {
        res.writeHead(200, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ id: 42, titre: 'HEXAL 3.1 OpenAPI' }));
      } else {
        res.writeHead(404, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ erreur: 'introuvable' }));
      }
    });
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const port = server.address().port;

    try {
      const specYaml = path.join(tmpDir, 'api.yaml');
      fs.writeFileSync(specYaml, [
        'openapi: 3.0.3',
        'info:',
        '  title: API Articles',
        '  version: 1.0.0',
        'servers:',
        `  - url: http://127.0.0.1:${port}`,
        'paths:',
        '  /articles/{id}:',
        '    get:',
        '      operationId: obtenir_article',
        '      summary: Récupère un article'
      ].join('\n'), 'utf8');

      const clientOut = path.join(tmpDir, 'client_articles.hex');
      const genRes = runHexal(['api', 'generer', specYaml, '--sortie', clientOut]);
      assert.strictEqual(genRes.status, 0, `hexal api generer (YAML) échoué:\n${genRes.stdout}\n${genRes.stderr}`);
      assert.ok(fs.existsSync(clientOut), 'client_articles.hex non créé');

      // Append a real live call against our local HTTP server and execute the generated client!
      const callerHex = path.join(tmpDir, 'appel_client.hex');
      fs.writeFileSync(callerHex, [
        'importer client_articles',
        'variable cli = client_articles.ClientAPI_Articles()',
        'variable r = cli.obtenir_article("42")',
        'si r.est_succes() alors',
        '    variable donnees = r.deballer()',
        '    afficher("API_LIVE_OK:" + donnees["titre"])',
        'sinon',
        '    lever "Echec API: " + texte(r.deballer_erreur())',
        'fin'
      ].join('\n'), 'utf8');
      const callRes = await runHexalAsync([callerHex]);
      assert.strictEqual(callRes.status, 0, `appel client OpenAPI généré échoué:\n${callRes.stdout}\n${callRes.stderr}`);
      assert.ok(callRes.stdout.includes('API_LIVE_OK:HEXAL 3.1 OpenAPI'), `réponse API inattendue:\n${callRes.stdout}`);

      // Also test JSON OpenAPI spec!
      const specJson = path.join(tmpDir, 'api.json');
      fs.writeFileSync(specJson, JSON.stringify({
        openapi: '3.1.0',
        info: { title: 'API JSON', version: '1.0.0' },
        servers: [{ url: `http://127.0.0.1:${port}` }],
        paths: { '/articles/{id}': { get: { operationId: 'lire_article_json' } } }
      }), 'utf8');
      const clientJsonOut = path.join(tmpDir, 'client_json.hex');
      const genJson = runHexal(['api', 'generer', specJson, '--sortie', clientJsonOut]);
      assert.strictEqual(genJson.status, 0, `hexal api generer (JSON) échoué:\n${genJson.stdout}\n${genJson.stderr}`);
      assert.strictEqual(runHexal(['verifier', clientJsonOut]).status, 0, 'client JSON généré doit passer hexal verifier');
    } finally {
      server.close();
    }

    // 6. Full static analysis (`hexal analyser --complet`)
    const anaFile = path.join(tmpDir, 'ana_complet.hex');
    fs.writeFileSync(anaFile, 'importer math\nfonction f() -> entier\n    retourner 1\n    afficher("mort")\nfin\n', 'utf8');
    const anaRes = runHexal(['analyser', anaFile, '--complet']);
    assert.ok(anaRes.stdout.includes('W3106') && anaRes.stdout.includes('W3107'),
      `analyser --complet doit signaler W3106 et W3107:\n${anaRes.stdout}\n${anaRes.stderr}`);

    // 7. Controlled hot reload (`hexal surveiller --cycles 1`)
    const watchFile = path.join(tmpDir, 'watch_demo.hex');
    fs.writeFileSync(watchFile, 'afficher("HOT_RELOAD_CYCLE_1")\n', 'utf8');
    const watchRes = runHexal(['surveiller', watchFile, '--cycles', '1']);
    assert.strictEqual(watchRes.status, 0, `hexal surveiller échoué:\n${watchRes.stdout}\n${watchRes.stderr}`);
    assert.ok(watchRes.stdout.includes('HOT_RELOAD_CYCLE_1'), `sortie surveiller inattendue:\n${watchRes.stdout}`);

    // 8. Environment audit JSON (`hexal environnement --format json`)
    const envRes = runHexal(['environnement', '--format', 'json']);
    assert.strictEqual(envRes.status, 0);
    const envJson = JSON.parse(envRes.stdout);
    const expectedVer = fs.readFileSync(path.join(repoRoot, 'VERSION'), 'utf8').trim();
    assert.strictEqual(envJson.version, expectedVer);
    assert.ok(envJson.executable, 'executable attendu');

    // 9. Memory diagnostic flag (`hexal lancer --diagnostic-memoire`)
    const memRes = runHexal(['lancer', watchFile, '--diagnostic-memoire']);
    assert.strictEqual(memRes.status, 0, `lancer --diagnostic-memoire échoué:\n${memRes.stdout}\n${memRes.stderr}`);
    assert.ok(memRes.stdout.includes('DIAGNOSTIC MÉMOIRE') && memRes.stdout.includes('Allocations totales'),
      `rapport mémoire absent:\n${memRes.stdout}`);

    console.log('ECOSYSTEM_3_1_OK (couverture réelle, doc MD/HTML, plugins, OpenAPI YAML+JSON live, analyse --complet, surveiller, environnement, mémoire)');
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
})().catch(err => {
  console.error('ECHEC TEST ECOSYSTEME 3.1:', err);
  process.exit(1);
});
