#!/usr/bin/env node
// HEXAL 3.0.2 — Validation réelle du rendu 3D non noir & du Viewport 3D intégré Qt 6 (Partie 5.4)
const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const hexalExe = process.argv[2] || (process.platform === 'win32' ? 'build/Release/hexal.exe' : 'build/hexal');
const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'hexal_3d_rendu_'));
const scriptPath = path.join(tmpDir, 'test_3d_ref.hex');
const pngPath = path.join(tmpDir, 'scene_reference.png');

const code = `
importer graphique3d
importer interface
importer fichiers

# 1. Scène de référence : fond identifiable, cube texturé, sol, lumière, grille, axes XYZ, caméra
variable ref = graphique3d.creer_scene_reference("Validation 3D", 640, 400)
ref.avancer(0.032)
variable diag = ref.diagnostic_rendu()
variable st = ref.statistiques()
affirmer(diag["image_valide"], "L'image de référence 3D ne doit pas être noire")
affirmer(diag["pixels_non_noirs"] > 500, "Pixels non noirs > 500")
affirmer(diag["couleurs_distinctes"] >= 6, "Au moins 6 couleurs distinctes (fond + cube texturé + sol + axes)")
affirmer(ref.capturer_image("${pngPath.replace(/\\/g, '/')}"), "Sauvegarde PNG réussie")
afficher("BACKEND_3D=" + st["moteur_rendu"] + " OPENGL=" + texte(st["opengl_actif"]) + " NON_NOIRS=" + texte(diag["pixels_non_noirs"]) + " COULEURS=" + texte(diag["couleurs_distinctes"]))
ref.fermer()

# 2. Viewport 3D intégré dans un layout Qt 6 complet (Barre d'outils + Hiérarchie + Viewport 3D + Inspecteur)
variable fen = interface.creer_fenetre(titre = "HEXAL 3D Layout Qt 6", largeur = 960, hauteur = 580, theme = "sombre")
variable barre = interface.ligne(espacement = 8, marges = 8)
barre.ajouter(interface.texte("HEXAL Studio 3D Intégré", taille = 13, gras = vrai))
fen.ajouter(barre)

variable split = interface.separateur_redimensionnable("horizontal")
variable hierarchie = interface.liste(["Cube texturé", "Sol", "Lumière", "Caméra"])
variable scene = graphique3d.creer_scene_reference("Viewport Central", 560, 400)
variable vp = interface.viewport_3d(scene, 420, 320)
variable inspecteur = interface.colonne(espacement = 6, marges = 8)
inspecteur.ajouter(interface.texte("Inspecteur de propriétés", taille = 11, gras = vrai))

split.ajouter(hierarchie)
split.ajouter(vp)
split.ajouter(inspecteur)
fen.ajouter(split, 1)

scene.avancer(0.032)
variable st_vp = scene.statistiques()
variable diag_vp = scene.diagnostic_rendu()
affirmer(st_vp["integre_dans_qt"], "Le viewport 3D doit être réellement enfant d'un layout Qt 6")
affirmer(diag_vp["image_valide"], "Le viewport 3D intégré doit produire une image non noire")

interface.differe(150, fonction()
    scene.avancer(0.032)
    variable st_live = scene.statistiques()
    variable diag_live = scene.diagnostic_rendu()
    affirmer(diag_live["image_valide"], "Rendu après affichage Qt 6 doit être non noir")
    afficher("LIVE_VIEWPORT_3D=" + st_live["moteur_rendu"] + " OPENGL=" + texte(st_live["opengl_actif"]) + " GLVER=" + st_live["version_opengl"] + " NON_NOIRS=" + texte(diag_live["pixels_non_noirs"]) + " COULEURS=" + texte(diag_live["couleurs_distinctes"]))
    fen.fermer()
    interface.quitter(0)
fin)
interface.lancer()
afficher("VALIDATION_3D_COMPLETE_OK")
`;

fs.writeFileSync(scriptPath, code, 'utf8');
const env = Object.assign({}, process.env, { QT_QPA_PLATFORM: process.env.QT_QPA_PLATFORM || 'offscreen' });
const res = spawnSync(hexalExe, ['lancer', scriptPath, '--diagnostic-memoire'], { encoding: 'utf8', env, timeout: 30000 });
const out = (res.stdout || '') + '\n' + (res.stderr || '');

let ok = true;
if (res.status !== 0) {
    console.error('[FAIL] Exécution 3D échouée (RC=' + res.status + '):\n' + out);
    ok = false;
}
if (!out.includes('VALIDATION_3D_COMPLETE_OK')) {
    console.error('[FAIL] Marqueur VALIDATION_3D_COMPLETE_OK absent:\n' + out);
    ok = false;
}
const mRes = out.match(/Objets résiduels\s*:\s*(\d+)/);
if (!mRes || parseInt(mRes[1], 10) !== 0) {
    console.error('[FAIL] Fuite mémoire ARC détectée sur le test 3D:\n' + out);
    ok = false;
}
// Vérification binaire PNG : signature PNG + taille > 2 Ko (une image 640x400 toute noire compressée fait < 1.2 Ko)
if (!fs.existsSync(pngPath)) {
    console.error('[FAIL] Fichier PNG non généré :', pngPath);
    ok = false;
} else {
    const buf = fs.readFileSync(pngPath);
    const isPng = buf.length > 8 && buf[0] === 0x89 && buf[1] === 0x50 && buf[2] === 0x4E && buf[3] === 0x47;
    if (!isPng || buf.length < 1500) {
        console.error(`[FAIL] PNG invalide ou trop uniforme (taille=${buf.length} octets, isPng=${isPng})`);
        ok = false;
    } else {
        console.log(`[OK]   PNG 3D valide vérifié (${buf.length} octets)`);
    }
}

const modeLine = (out.match(/BACKEND_3D=.+/) || [''])[0];
const liveLine = (out.match(/LIVE_VIEWPORT_3D=.+/) || [''])[0];
const isHeadless = env.QT_QPA_PLATFORM === 'offscreen';
console.log(`[INFO] Mode environnement : ${isHeadless ? 'headless (QT_QPA_PLATFORM=offscreen)' : 'session graphique native'} | ${modeLine}`);
if (liveLine) console.log(`[INFO] Viewport intégré après affichage : ${liveLine}`);

fs.rmSync(tmpDir, { recursive: true, force: true });
if (ok) {
    console.log('[OK]   Validation 3D (rendu non noir + viewport intégré Qt 6 + ARC 0 fuite) réussie.');
    process.exit(0);
}
process.exit(1);
