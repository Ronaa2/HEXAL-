#!/usr/bin/env node
// HEXAL 3.0.2 — Tests de fiabilisation Sema (E3037/E3038/E3032), collision `texte`, et exécution native PE
const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const hexalExe = process.argv[2] || (process.platform === 'win32' ? 'build/Release/hexal.exe' : 'build/hexal');
const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'hexal_sema_302_'));
let passed = 0, failed = 0;

function check(cond, label, detail = '') {
    if (cond) { console.log(`[OK]   ${label}`); passed++; }
    else { console.error(`[FAIL] ${label}${detail ? '\n       ' + detail : ''}`); failed++; }
}

function expectSemaError(name, code, expectedCode) {
    const f = path.join(tmpDir, `${name}.hex`);
    fs.writeFileSync(f, code, 'utf8');
    const r1 = spawnSync(hexalExe, ['verifier', f], { encoding: 'utf8' });
    const out1 = (r1.stdout || '') + '\n' + (r1.stderr || '');
    check(r1.status !== 0 && out1.includes(expectedCode), `hexal verifier rejette ${name} avec ${expectedCode}`, out1.slice(0, 300));

    const r2 = spawnSync(hexalExe, ['analyser', f, '--complet', '--format', 'json'], { encoding: 'utf8' });
    const out2 = (r2.stdout || '') + '\n' + (r2.stderr || '');
    check(out2.includes(expectedCode), `hexal analyser --complet détecte ${expectedCode} sur ${name}`, out2.slice(0, 300));
}

try {
    // 1. Coexistence `importer texte` + `texte(...)` + `.vers_texte()` + variable locale + alias
    const fCoex = path.join(tmpDir, 'coex_texte.hex');
    fs.writeFileSync(fCoex, `
importer texte
importer texte comme tmod
variable n: entier = 42
variable s1 = texte(n)
variable s2 = texte.majuscules("hexal")
variable s3 = tmod.minuscules("BONJOUR")
variable s4 = n.vers_texte()
fonction test_ombre() -> texte
    variable texte = "local"
    retourner texte.majuscules()
fin
affirmer(s1 == "42", "texte(42)")
affirmer(s2 == "HEXAL", "texte.majuscules")
affirmer(s3 == "bonjour", "alias tmod")
affirmer(s4 == "42", "vers_texte")
affirmer(test_ombre() == "LOCAL", "variable locale ombre le module")
afficher("COEX_TEXTE_OK:" + s1 + ":" + s2 + ":" + s4)
`, 'utf8');
    const rVer = spawnSync(hexalExe, ['verifier', fCoex], { encoding: 'utf8' });
    check(rVer.status === 0, 'Coexistence texte : hexal verifier OK', rVer.stderr);
    const rVm = spawnSync(hexalExe, ['lancer', fCoex, '--diagnostic-memoire'], { encoding: 'utf8' });
    check(rVm.status === 0 && rVm.stdout.includes('COEX_TEXTE_OK:42:HEXAL:42') && /Objets résiduels\s*:\s*0/.test(rVm.stdout),
        'Coexistence texte : exécution VM + ARC 0 fuite', rVm.stdout + rVm.stderr);

    // Test compilation native x86-64 autonome sur Windows
    if (process.platform === 'win32') {
        const outExe = path.join(tmpDir, 'coex_texte.exe');
        const rComp = spawnSync(hexalExe, ['compiler', fCoex, '-o', outExe], { encoding: 'utf8' });
        check(rComp.status === 0 && fs.existsSync(outExe), 'Coexistence texte : compilation native x86-64 PE', rComp.stderr);
        if (fs.existsSync(outExe)) {
            const rNat = spawnSync(outExe, [], { encoding: 'utf8' });
            check(rNat.status === 0 && rNat.stdout.includes('COEX_TEXTE_OK:42:HEXAL:42'),
                'Coexistence texte : exécutable natif autonome identique à la VM', rNat.stdout + rNat.stderr);
        }
    }

    // 2. Tests négatifs Sema exhaustifs (Partie 3.2)
    expectSemaError('appel_module_math', 'importer math\nvariable x = math(4)\n', 'E3037');
    expectSemaError('appel_alias_texte', 'importer texte comme t\nvariable x = t(42)\n', 'E3037');
    expectSemaError('appel_entier', 'variable n: entier = 7\nvariable y = n()\n', 'E3037');
    expectSemaError('appel_texte_val', 'variable s: texte = "abc"\nvariable y = s()\n', 'E3037');
    expectSemaError('appel_constante_module', 'importer math\nvariable y = math.PI()\n', 'E3037');
    expectSemaError('methode_inexistante_texte', 'variable s: texte = "abc"\nvariable y = s.introuvable()\n', 'E3038');
    expectSemaError('methode_inexistante_liste', 'variable l: liste = [1, 2]\nvariable y = l.introuvable()\n', 'E3038');
    expectSemaError('methode_inexistante_entier', 'variable n: entier = 10\nvariable y = n.introuvable()\n', 'E3038');
    expectSemaError('membre_inexistant_classe', 'classe User\n    champ nom: texte = ""\nfin\nvariable u = User()\nvariable z = u.inconnu\n', 'E3038');
    expectSemaError('arite_module_stdlib', 'importer math\nvariable y = math.racine()\n', 'E3032');
    expectSemaError('membre_module_absent', 'importer math\nvariable y = math.inexistant(1)\n', 'E3029');
    expectSemaError('variable_non_declaree', 'afficher(variable_fantome)\n', 'E3021');
    expectSemaError('type_retour_incompatible', 'fonction f() -> entier\n    retourner "pas_entier"\nfin\n', 'E3016');

} finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
}

console.log(`\nBilan tests Sema & coexistence 3.0.2 : ${passed} réussi(s), ${failed} échec(s).`);
process.exit(failed === 0 ? 0 : 1);
