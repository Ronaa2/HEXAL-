// ============================================================================
// HEXAL 3.1.0 — Validateur CI anti-dérive pour HEXAL_AI_CONTEXT.md
// Vérifie automatiquement :
//   1. Cohérence exacte de la version (`VERSION` === `HEXAL_AI_CONTEXT.md` === `hexal`)
//   2. Synchronisation entre `HEXAL_AI_CONTEXT.md` et `docs/ai/HEXAL_AI_CONTEXT.md`
//   3. Présence de TOUS les 31 modules standard officiels
//   4. Zéro module ou fonction inventée dans tous les appels `module.fn(` du document
//   5. Validation réelle (`hexal verifier`) et exécution réelle (`hexal`) de TOUS
//      les exemples marqués `<!-- verifier -->` et `<!-- executer -->`!
// ============================================================================
const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const assert = require('assert');

const repoRoot = path.resolve(__dirname, '..');
const hexalBin = process.argv[2] || path.join(repoRoot, process.platform === 'win32' ? 'hexal.exe' : 'hexal');

const version = fs.readFileSync(path.join(repoRoot, 'VERSION'), 'utf8').trim();
const aiContextPath = path.join(repoRoot, 'HEXAL_AI_CONTEXT.md');
const aiContextMirrorPath = path.join(repoRoot, 'docs', 'ai', 'HEXAL_AI_CONTEXT.md');
const agentsPath = path.join(repoRoot, 'AGENTS.md');

assert.ok(fs.existsSync(aiContextPath), 'HEXAL_AI_CONTEXT.md introuvable à la racine du dépôt !');
assert.ok(fs.existsSync(agentsPath), 'AGENTS.md introuvable à la racine du dépôt !');

const md = fs.readFileSync(aiContextPath, 'utf8');
assert.ok(md.includes(`\`${version}\``), `HEXAL_AI_CONTEXT.md ne mentionne pas la version exacte ${version}`);

if (fs.existsSync(aiContextMirrorPath)) {
  const mirror = fs.readFileSync(aiContextMirrorPath, 'utf8');
  assert.strictEqual(mirror.replace(/\r\n/g, '\n'), md.replace(/\r\n/g, '\n'),
    'docs/ai/HEXAL_AI_CONTEXT.md a dérivé par rapport à HEXAL_AI_CONTEXT.md !');
}

// 1. Load ground-truth API registry directly from `hexal documentation --format json`
const docRun = spawnSync(hexalBin, ['documentation', '--format', 'json'], { cwd: repoRoot, encoding: 'utf8', timeout: 20000 });
assert.strictEqual(docRun.status, 0, `hexal documentation --format json a échoué : ${docRun.stderr}`);
const docJson = JSON.parse(docRun.stdout);
assert.strictEqual(docJson.version_hexal, version, 'Version compilateur !== VERSION');

const realModules = new Map();
for (const [modName, members] of Object.entries(docJson.modules)) {
  realModules.set(modName, new Set(members.map(m => m.nom)));
}

// 2. Verify all 31 real standard modules are documented in HEXAL_AI_CONTEXT.md
const missingMods = [];
for (const modName of realModules.keys()) {
  const re = new RegExp(`\\b${modName}\\b`);
  if (!re.test(md)) missingMods.push(modName);
}
assert.strictEqual(missingMods.length, 0, `Modules standard manquants dans HEXAL_AI_CONTEXT.md : ${missingMods.join(', ')}`);

// 3. Scan EVERY `module.member(` call across the entire HEXAL_AI_CONTEXT.md and reject invented APIs!
const inventedCalls = [];
const callRe = /\b([a-z][a-z0-9_]*)\.([a-zA-Z_][a-zA-Z0-9_]*)\s*\(/g;
let m;
while ((m = callRe.exec(md)) !== null) {
  const [, mod, fn] = m;
  if (realModules.has(mod)) {
    if (!realModules.get(mod).has(fn)) {
      inventedCalls.push(`${mod}.${fn}()`);
    }
  }
}
assert.strictEqual(inventedCalls.length, 0,
  `Fonctions inexistantes détectées dans HEXAL_AI_CONTEXT.md : ${[...new Set(inventedCalls)].join(', ')}`);

// 4. Verify all 40 mandatory section headers exist
for (let i = 1; i <= 40; i++) {
  const secRe = new RegExp(`^## ${i}\\.\\s+`, 'm');
  assert.ok(secRe.test(md), `Section obligatoire ## ${i}. absente de HEXAL_AI_CONTEXT.md !`);
}

// 5. Extract and verify/execute every annotated ```hexal block (`<!-- verifier -->` / `<!-- executer -->`)
const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'hexal-aicontext-'));
let verifiedCount = 0;
let executedCount = 0;
try {
  const blockRe = /<!--\s*(verifier|executer)\s*-->\s*\r?\n```hexal\r?\n([\s\S]*?)```/g;
  let bm;
  let idx = 0;
  while ((bm = blockRe.exec(md)) !== null) {
    idx++;
    const mode = bm[1];
    const code = bm[2];
    const fp = path.join(tmpDir, `exemple_${idx}.hex`);
    fs.writeFileSync(fp, code, 'utf8');

    const vr = spawnSync(hexalBin, ['verifier', fp], {
      cwd: repoRoot, encoding: 'utf8', timeout: 20000,
      env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' }
    });
    assert.strictEqual(vr.status, 0, `Exemple #${idx} (${mode}) invalide à la vérification :\n${vr.stdout}\n${vr.stderr}`);
    verifiedCount++;

    if (mode === 'executer') {
      const rr = spawnSync(hexalBin, [fp], {
        cwd: repoRoot, encoding: 'utf8', timeout: 20000,
        env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' }
      });
      assert.strictEqual(rr.status, 0, `Exemple #${idx} a échoué à l'exécution :\n${rr.stdout}\n${rr.stderr}`);
      executedCount++;
    }
  }
  assert.ok(verifiedCount >= 10 && executedCount >= 7,
    `Trop peu d'exemples validés dans HEXAL_AI_CONTEXT.md (vérifiés=${verifiedCount}, exécutés=${executedCount})`);

  console.log(`AI_CONTEXT_VALIDATOR_OK (v${version}, ${realModules.size} modules vérifiés, 0 API inventée, ${verifiedCount} exemples vérifiés, ${executedCount} exécutés)`);
} finally {
  fs.rmSync(tmpDir, { recursive: true, force: true });
}
