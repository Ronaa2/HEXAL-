#!/usr/bin/env node
// HEXAL 3.0.2 — Suite automatisée de validation mémoire ARC, cycles et exceptions (Partie 4.3)
const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const hexalExe = process.argv[2] || (process.platform === 'win32' ? 'build/Release/hexal.exe' : 'build/hexal');
const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'hexal_arc_test_'));

let passed = 0;
let failed = 0;

function runCase(name, code, expectRc) {
    const file = path.join(tmpDir, `${name}.hex`);
    fs.writeFileSync(file, code, 'utf8');
    const env = Object.assign({}, process.env, { QT_QPA_PLATFORM: 'offscreen' });
    const res = spawnSync(hexalExe, ['lancer', file, '--diagnostic-memoire'], { encoding: 'utf8', env, timeout: 25000 });
    const combined = (res.stdout || '') + '\n' + (res.stderr || '');
    const mRes = combined.match(/Objets résiduels\s*:\s*(\d+)/);
    const mAlloc = combined.match(/Allocations totales\s*:\s*(\d+)/);
    const residual = mRes ? parseInt(mRes[1], 10) : -1;
    const allocs = mAlloc ? parseInt(mAlloc[1], 10) : 0;

    const rcOk = (expectRc === 'nonzero') ? (res.status !== 0) : (res.status === expectRc);
    if (rcOk && residual === 0) {
        console.log(`[OK]   ${name.padEnd(32)} (RC=${res.status}, allocs=${allocs}, résiduels=0)`);
        passed++;
    } else {
        console.error(`[FAIL] ${name.padEnd(32)} (RC=${res.status}, attendu=${expectRc}, résiduels=${residual})`);
        console.error(combined.slice(0, 600));
        failed++;
    }
}

try {
    // 1. Exception interceptée
    runCase('01_exception_interceptee', `
fonction diviser(a: entier, b: entier) -> entier
    retourner a // b
fin
variable msg = ""
essayer
    variable x = diviser(10, 0)
attraper e
    msg = e.type + ":" + e.message
fin
affirmer(msg.contient("ErreurDivisionZero"), "interceptée")
`, 0);

    // 2. Exception non interceptée (ErreurDivisionZero)
    runCase('02_exception_non_interceptee_div0', `
importer texte
importer math
variable data = [1, 2, 3, "abc", {"cle": "valeur"}]
variable x = 10 / 0
afficher(data, x)
`, 'nonzero');

    // 3. Exception non interceptée (ErreurType) avec objets, fermetures et dictionnaires en pile
    runCase('03_exception_non_interceptee_type', `
classe Boite
    champ contenu: auto = nul
    constructeur(v)
        moi.contenu = v
    fin
fin
fonction profond(n: entier)
    variable b = Boite({"n": n, "liste": [1, 2, 3]})
    si n > 0 alors
        retourner profond(n - 1)
    fin
    lever ErreurType("Type dynamique invalide à profondeur 0")
    retourner b
fin
profond(6)
`, 'nonzero');

    // 4. Fonctions imbriquées + récursion locale + fermeture capturée
    runCase('04_fermeture_recursion_locale', `
fonction fabriquer()
    variable facteur = 10
    fonction rec(n: entier) -> entier
        si n <= 1 alors retourner 1 fin
        retourner n * rec(n - 1)
    fin
    retourner fonction(x: entier) -> entier
        retourner rec(x) + facteur
    fin
fin
variable f = fabriquer()
affirmer(f(5) == 130, "fact(5) + 10 == 130")
`, 0);

    // 5. Cycles de références : liste, dictionnaire, objets mutuels, fermeture cyclique
    runCase('05_cycles_references_multiples', `
importer systeme
classe Noeud
    champ nom: texte = ""
    champ suivant: auto = nul
    constructeur(n: texte)
        moi.nom = n
    fin
fin
fonction creer_cycles()
    variable l = []
    l.ajouter(l)
    variable d = {}
    d["moi"] = d
    variable a = Noeud("A")
    variable b = Noeud("B")
    a.suivant = b
    b.suivant = a
fin
repeter 5 fois
    creer_cycles()
fin
variable lib = systeme.collecter_cycles()
affirmer(lib >= 10, "collecter_cycles a libéré les cycles")
`, 0);

    // 6. Création et destruction répétées (stress test 500 itérations)
    runCase('06_stress_alloc_liberation', `
variable i = 0
tantque i < 500 faire
    variable tmp = {"idx": i, "items": [i, i + 1, "val_" + texte(i)]}
    affirmer(tmp["idx"] == i, "ok")
    i += 1
fin
`, 0);

    // 7. Callback graphique Qt 6 + exception non interceptée avant interface.lancer()!
    runCase('07_qt_callback_exception_non_interceptee', `
importer interface
variable fen = interface.creer_fenetre(titre = "Test ARC Qt", largeur = 400, hauteur = 300)
variable btn = interface.bouton("Action")
variable compteur = 0
btn.quand_clique(fonction()
    compteur += 1
    fen.definir_titre("Clic " + texte(compteur))
fin)
fen.ajouter(btn)
# Provoque une exception non interceptée volontaire alors que fen + btn + callback capturent fen!
lever ErreurType("Exception simulée avant lancement Qt")
`, 'nonzero');

    // 8. Bus d'événements + fermeture + exception
    runCase('08_evenements_fermeture_propre', `
importer evenements
variable bus = evenements.creer_bus()
variable cpt = 0
variable id = bus.abonner("test", fonction(d)
    cpt += d["v"]
fin)
bus.emettre("test", {"v": 42})
affirmer(cpt == 42, "event reçu")
bus.desabonner(id)
bus.vider()
`, 0);

} finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
}

console.log(`\nBilan tests mémoire ARC : ${passed} réussi(s), ${failed} échec(s).`);
process.exit(failed === 0 ? 0 : 1);
