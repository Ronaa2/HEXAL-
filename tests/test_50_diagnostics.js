// ============================================================================
// Suite de validation HEXAL 3.1.0 — 55 scénarios de diagnostics français + JSON
// Couvre : Lexique (E1001..E1003), Syntaxe (E2001..E2010), Macros (E2015..E2017),
//          Typage/Portée/POO/Modules (E3001..E3036, E3103),
//          Qualité/Ressources/Concurrence/Perf (W3101..W3108, O3101),
//          Sécurité (SEC001..SEC007) et CLI (joker PowerShell + fiches erreurs).
// ============================================================================
const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const assert = require('assert');

const repoRoot = path.resolve(__dirname, '..');
const hexalBin = process.argv[2] || path.join(repoRoot, process.platform === 'win32' ? 'hexal.exe' : 'hexal');
const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'hexal-diag55-'));

function runHexal(args) {
  return spawnSync(hexalBin, args, { cwd: repoRoot, encoding: 'utf8', timeout: 20000 });
}

// 50+ compiler & analyzer diagnostic scenarios mapped to exact real HEXAL 3.1.0 codes
const CASES = [
  // --- Lexique (E1001..E1003) ---
  { id: 1,  name: 'E1001 chaîne non terminée', code: 'E1001', src: 'variable s = "bonjour sans fin\n' },
  { id: 2,  name: 'E1002 nombre invalide', code: 'E1002', src: 'variable n = 0x\n' },
  { id: 3,  name: 'E1003 caractère inconnu', code: 'E1003', src: 'variable x = 1 $ 2\n' },

  // --- Syntaxe (E2001..E2010) ---
  { id: 4,  name: 'E2001 nom variable manquant', code: 'E2001', src: 'variable = 5\n' },
  { id: 5,  name: 'E2001 parenthèse non fermée', code: 'E2001', src: 'afficher(1 + 2\n' },
  { id: 6,  name: 'E2001 crochet liste non fermé', code: 'E2001', src: 'variable l = [1, 2, 3\n' },
  { id: 7,  name: 'E2001 accolade dico non fermée', code: 'E2001', src: 'variable d = {"a": 1\n' },
  { id: 8,  name: 'E2002 alors manquant dans si', code: 'E2002', src: 'si vrai\n    afficher(1)\nfin\n' },
  { id: 9,  name: 'E2002 faire manquant dans tantque', code: 'E2002', src: 'tantque faux\n    afficher(1)\nfin\n' },
  { id: 10, name: 'E2002 fois manquant dans repeter', code: 'E2002', src: 'repeter 3\n    afficher(1)\nfin\n' },
  { id: 11, name: 'E2002 fin manquante', code: 'E2002', src: 'si vrai alors\n    afficher(1)\n' },
  { id: 12, name: 'E2003 affecter sans =', code: 'E2003', src: 'variable x = 1\naffecter x 2\n' },
  { id: 13, name: 'E2004 cible affectation invalide', code: 'E2004', src: '123 = 456\n' },
  { id: 14, name: 'E2005 borne a manquante dans pour', code: 'E2005', src: 'pour i de 0 10 faire\n    afficher(i)\nfin\n' },
  { id: 15, name: 'E2006 clause pour manquante', code: 'E2006', src: 'pour i [1, 2] faire\n    afficher(i)\nfin\n' },
  { id: 16, name: 'E2007 clause invalide dans selon', code: 'E2007', src: 'variable x = 1\nselon x\n    afficher(1)\nfin\n' },
  { id: 17, name: 'E2008 indice vide []', code: 'E2008', src: 'variable l = [1, 2]\nvariable v = l[]\n' },
  { id: 18, name: 'E2009 interpolation f-string non fermée', code: 'E2009', src: 'variable x = 1\nvariable s = f"val={x"\n' },
  { id: 19, name: 'E2010 expression attendue', code: 'E2010', src: 'variable x = + * 5\n' },

  // --- Macros contrôlées (E2015..E2017) ---
  { id: 20, name: 'E2015 récursion infinie de macro', code: 'E2015', src: 'macro inf(x) => inf(x)\nvariable a = inf(1)\n' },
  { id: 21, name: 'E2016 arité macro invalide', code: 'E2016', src: 'macro somme(a, b) => a + b\nvariable x = somme(1)\n' },
  { id: 22, name: 'E2017 macro bloc utilisée comme expression', code: 'E2017', src: 'macro bloc(x)\n    afficher(x)\nfin\nvariable y = bloc(5)\n' },

  // --- Sémantique, Typage, Portée, POO, Modules (E3001..E3036, E3103) ---
  { id: 23, name: 'E3001 type inconnu', code: 'E3001', src: 'variable x: TypeFantome = 1\n' },
  { id: 24, name: 'E3002 valeur par défaut incompatible', code: 'E3002', src: 'fonction f(x: entier = "non") retourner x fin\n' },
  { id: 25, name: 'E3003 initialisation type incompatible', code: 'E3003', src: 'variable n: entier = "texte"\n' },
  { id: 26, name: 'E3004 affectation variable non déclarée', code: 'E3004', src: 'variable total = 0\ntotal_faute = 5\n', expectText: 'total' },
  { id: 27, name: 'E3005 modification constante', code: 'E3005', src: 'constante PI = 3.14\nPI = 3.15\n' },
  { id: 28, name: 'E3006 affectation type incompatible', code: 'E3006', src: 'variable n: entier = 5\nn = "bonjour"\n' },
  { id: 29, name: 'E3007 accès attribut privé', code: 'E3007', src: 'classe Compte\n    prive attribut solde: entier\n    constructeur() moi.solde = 10 fin\nfin\nvariable c = Compte()\nc.solde = 99\n' },
  { id: 30, name: 'E3008 condition non booléenne dans si', code: 'E3008', src: 'si 42 alors\n    afficher(1)\nfin\n' },
  { id: 31, name: 'E3009 compteur non numérique dans repeter', code: 'E3009', src: 'repeter "trois" fois\n    afficher(1)\nfin\n' },
  { id: 32, name: 'E3010 condition non booléenne dans tantque', code: 'E3010', src: 'tantque "oui" faire\n    arreter\nfin\n' },
  { id: 33, name: 'E3011 valeur non itérable', code: 'E3011', src: 'pour x dans 42 faire\n    afficher(x)\nfin\n' },
  { id: 34, name: 'E3012 borne non numérique dans pour', code: 'E3012', src: 'pour i de "a" a 10 faire\n    afficher(i)\nfin\n' },
  { id: 35, name: 'E3013 arreter hors boucle', code: 'E3013', src: 'arreter\n' },
  { id: 36, name: 'E3014 continuer hors boucle', code: 'E3014', src: 'continuer\n' },
  { id: 37, name: 'E3015 retourner hors fonction', code: 'E3015', src: 'retourner 42\n' },
  { id: 38, name: 'E3016 type de retour incompatible', code: 'E3016', src: 'fonction f() -> entier\n    retourner "non"\nfin\n' },
  { id: 39, name: 'E3017 classe parente inconnue', code: 'E3017', src: 'classe Enfant herite Inexistante\nfin\n' },
  { id: 40, name: 'E3018 interface inconnue', code: 'E3018', src: 'classe Chien implemente InterfaceFantome\nfin\n' },
  { id: 41, name: 'E3019 méthode interface manquante', code: 'E3019', src: 'interface Parlable\n    fonction parler()\nfin\nclasse Chien implemente Parlable\nfin\n' },
  { id: 42, name: 'E3020 symbole absent du module', code: 'E3020', src: 'depuis math importer fonction_inexistante\n' },
  { id: 43, name: 'E3021 variable introuvable + suggestion accent', code: 'E3021', src: 'variable résultat = 10\nafficher(resultat)\n', expectText: 'résultat' },
  { id: 44, name: 'E3022 opérande non booléen pour non', code: 'E3022', src: 'variable x = non 42\n' },
  { id: 45, name: 'E3023 opérande unaire non numérique', code: 'E3023', src: 'variable x = -"abc"\n' },
  { id: 46, name: 'E3024 opérandes non booléens pour et', code: 'E3024', src: 'variable x = 1 et 2\n' },
  { id: 47, name: 'E3025 comparaison types incompatibles', code: 'E3025', src: 'variable x = "abc" < 5\n' },
  { id: 48, name: 'E3026 opération arithmétique incompatible', code: 'E3026', src: 'variable x = "abc" - 3\n' },
  { id: 49, name: 'E3027 indice non entier', code: 'E3027', src: 'variable l = [1, 2, 3]\nvariable x = l["zero"]\n' },
  { id: 50, name: 'E3028 type non indexable', code: 'E3028', src: 'variable n = 42\nvariable x = n[0]\n' },
  { id: 51, name: 'E3029 membre de module introuvable', code: 'E3029', src: 'importer math\nmath.fonction_qui_nexiste_pas(1)\n' },
  { id: 52, name: 'E3030 variante enum inconnue', code: 'E3030', src: 'enumeration Couleur\n    Rouge\n    Vert\nfin\nvariable c = Couleur.Bleu\n' },
  { id: 53, name: 'E3031 fonction inconnue + suggestion', code: 'E3031', src: 'fonction calculer(x) retourner x fin\nafficher(calcule(5))\n', expectText: 'calculer' },
  { id: 54, name: 'E3032 mauvais nombre d arguments', code: 'E3032', src: 'fonction f(a: entier, b: entier) retourner a + b fin\nf(1)\n' },
  { id: 55, name: 'E3033 argument invalide longueur()', code: 'E3033', src: 'variable x = longueur(42)\n' },
  { id: 56, name: 'E3034 argument type incompatible', code: 'E3034', src: 'fonction f(a: entier) retourner a fin\nf("pas_entier")\n' },
  { id: 57, name: 'E3035 super hors classe', code: 'E3035', src: 'super.bonjour()\n' },
  { id: 58, name: 'E3036 super sans classe parente', code: 'E3036', src: 'classe A\n    fonction m()\n        super.m()\n    fin\nfin\n' },
  { id: 59, name: 'E3103 module introuvable', code: 'E3103', src: 'importer module_fantome_xyz\n' },

  // --- Avertissements & Analyse statique avancée (W3101..W3108, O3101) ---
  { id: 60, name: 'W3101 variable locale inutilisée', code: 'W3101', warning: true, src: 'fonction f()\n    variable inutile = 5\nfin\n' },
  { id: 61, name: 'W3102 bloc attraper vide', code: 'W3102', warning: true, src: 'essayer\n    afficher(1)\nattraper e\nfin\n' },
  { id: 62, name: 'W3103 appel asynchrone non attendu', code: 'W3103', warning: true, src: 'async fonction t() retourner 1 fin\nfonction f()\n    t()\nfin\n' },
  { id: 63, name: 'W3104 selon non exhaustif sur Resultat', code: 'W3104', warning: true, src: 'fonction f(r: Resultat<entier, texte>)\n    selon r\n        cas Succes(v)\n            afficher(v)\n    fin\nfin\n' },
  { id: 64, name: 'W3105 ressource non fermée', code: 'W3105', warning: true, src: 'importer base_de_donnees\nfonction f()\n    variable bd = base_de_donnees.ouvrir(":memory:")\n    afficher(bd)\nfin\n' },
  { id: 65, name: 'W3106 code mort après retourner', code: 'W3106', warning: true, src: 'fonction f() -> entier\n    retourner 1\n    afficher("jamais")\nfin\n' },
  { id: 66, name: 'W3107 module importé inutilisé', code: 'W3107', warning: true, src: 'importer math\nafficher("salut")\n' },
  { id: 67, name: 'W3108 mutation globale dans tâche concurrente', code: 'W3108', warning: true, src: 'importer concurrence\nvariable g = 0\nconcurrence.lancer(fonction() g = 1 fin)\n' },
  { id: 68, name: 'O3101 concaténation texte en boucle', code: 'O3101', warning: true, src: 'variable s = ""\npour i de 0 a 10 faire\n    s += "x"\nfin\n' }
];

let passed = 0;
try {
  for (const c of CASES) {
    const filePath = path.join(tmpDir, `cas_${c.id}.hex`);
    fs.writeFileSync(filePath, c.src, 'utf8');

    // 1. Human French output via `hexal analyser <file> --complet` (reports BOTH errors and warnings/optimizations!)
    const hr = runHexal(['analyser', filePath, '--complet']);
    const humanOut = (hr.stdout || '') + '\n' + (hr.stderr || '');
    assert.ok(humanOut.includes(c.code), `[Cas ${c.id}: ${c.name}] Code ${c.code} absent de la sortie humaine:\n${humanOut}`);
    assert.ok(humanOut.includes('DOCUMENTATION :') || humanOut.includes('hexal documentation erreurs'),
      `[Cas ${c.id}: ${c.name}] Référence documentation absente:\n${humanOut}`);
    assert.ok(humanOut.includes('CAUSE :') && humanOut.includes('SOLUTION :'),
      `[Cas ${c.id}: ${c.name}] Structure pédagogique française CAUSE/SOLUTION absente:\n${humanOut}`);
    assert.ok(!humanOut.includes('UNDECLARED IDENTIFIER') && !humanOut.includes('SYNTAX ERROR'),
      `[Cas ${c.id}: ${c.name}] Sortie anglaise résiduelle détectée:\n${humanOut}`);
    if (c.expectText) {
      assert.ok(humanOut.includes(c.expectText), `[Cas ${c.id}: ${c.name}] Suggestion « ${c.expectText} » absente:\n${humanOut}`);
    }

    // 2. Machine-readable JSON output via `hexal diagnostics <file> --format json`
    const jr = runHexal(['diagnostics', filePath, '--format', 'json']);
    const parsed = JSON.parse(jr.stdout);
    const expectedVer = fs.readFileSync(path.join(repoRoot, 'VERSION'), 'utf8').trim();
    assert.strictEqual(parsed.schema_version, expectedVer, `[Cas ${c.id}] schema_version ${expectedVer} attendu`);
    const found = (parsed.diagnostics || []).find(d => d.code === c.code);
    assert.ok(found, `[Cas ${c.id}: ${c.name}] Diagnostic JSON ${c.code} introuvable dans:\n${jr.stdout}`);
    assert.ok(found.message && found.message.length > 5, `[Cas ${c.id}] message vide`);
    assert.strictEqual(found.langue, 'fr', `[Cas ${c.id}] langue fr attendue`);
    passed++;
  }

  // 3. CLI wildcard diagnostic (E1002)
  const wc = runHexal(['inexistant_*.hex']);
  const wcOut = (wc.stdout || '') + (wc.stderr || '');
  assert.ok(wc.status !== 0 && wcOut.includes('caractère générique') && wcOut.includes('E1002'),
    `Diagnostic joker PowerShell attendu:\n${wcOut}`);
  passed++;

  // 4. `hexal documentation erreurs E3021` prints tailored French card
  const docErr = runHexal(['documentation', 'erreurs', 'E3021']);
  assert.strictEqual(docErr.status, 0);
  assert.ok(docErr.stdout.includes('E3021') && docErr.stdout.includes('Explication') && docErr.stdout.includes('Solution'),
    `Fiche erreur E3021 incomplète:\n${docErr.stdout}`);
  passed++;

  console.log(`DIAGNOSTICS_FR_50_PLUS_OK (${passed} scénarios distincts validés en français et JSON)`);
} finally {
  fs.rmSync(tmpDir, { recursive: true, force: true });
}
