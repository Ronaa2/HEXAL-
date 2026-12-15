#!/usr/bin/env node
// HEXAL 3.0.2 — Test CI de francisation intégrale (Partie 7)
// Détecte les messages utilisateur en anglais non justifiés dans le CLI, les diagnostics et l'installateur.
const { spawnSync } = require('child_process');
const fs = require('fs');
const path = require('path');

const hexalExe = process.argv[2] || (process.platform === 'win32' ? 'build/Release/hexal.exe' : 'build/hexal');
let failed = 0;
let checked = 0;

const forbiddenEnglishPhrases = [
    /\bUsage:\b/,
    /\bUnknown command\b/i,
    /\bFile not found\b/i,
    /\bInvalid argument\b/i,
    /\bError:\s+[A-Z]/,
    /\bWarning:\s+[A-Z]/,
    /\bSuccess!\b/,
    /\bFailed to\b/i,
    /\bPlease install\b/i,
    /\bPress any key\b/i,
    /\bWelcome to HEXAL\b/i,
    /\bInstallation complete\b/i,
    /\bUninstall complete\b/i
];

function checkText(label, text) {
    checked++;
    for (const rx of forbiddenEnglishPhrases) {
        if (rx.test(text)) {
            console.error(`[FAIL] Message anglais non justifié détecté dans ${label} (motif ${rx})`);
            failed++;
            return;
        }
    }
    console.log(`[OK]   Francisation vérifiée : ${label}`);
}

// 1. Sorties CLI par défaut (français)
for (const args of [['aide'], ['version'], ['version', '--detail'], ['diagnostic'], ['environnement']]) {
    const r = spawnSync(hexalExe, args, { encoding: 'utf8' });
    checkText(`CLI hexal ${args.join(' ')}`, (r.stdout || '') + '\n' + (r.stderr || ''));
}

// 2. Erreur CLI sur commande inconnue et joker
{
    const r = spawnSync(hexalExe, ['commande_inconnue_xyz'], { encoding: 'utf8' });
    const out = (r.stdout || '') + '\n' + (r.stderr || '');
    checkText('CLI commande inconnue', out);
    if (!/inconnue|aide/i.test(out)) {
        console.error('[FAIL] Le message de commande inconnue doit être en français.');
        failed++;
    }
}

// 3. Installateur Windows (chaînes UI utilisateur en français)
const setupSrc = fs.readFileSync(path.join(process.cwd(), 'installer', 'hexal_setup.cpp'), 'utf8');
const wideLiterals = (setupSrc.match(/L"[^"]+"/g) || []).join('\n');
checkText('Installateur Windows (installer/hexal_setup.cpp)', wideLiterals);

// 4. Glossaire officiel & version unique dans VERSION
const version = fs.readFileSync(path.join(process.cwd(), 'VERSION'), 'utf8').trim();
const verOut = spawnSync(hexalExe, ['version'], { encoding: 'utf8' }).stdout || '';
if (!verOut.includes(version)) {
    console.error(`[FAIL] Incohérence de version : VERSION=${version} mais hexal version affiche "${verOut.trim()}"`);
    failed++;
} else {
    console.log(`[OK]   Cohérence VERSION (${version}) == hexal version`);
}

console.log(`\nBilan francisation CI : ${checked} contrôle(s), ${failed} anomalie(s).`);
process.exit(failed === 0 ? 0 : 1);
