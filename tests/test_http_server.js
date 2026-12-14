// Real external-process HTTP integration test for HEXAL 3.0.0 persistent HTTP server (`08_serveur_http.hex`)
const { spawn } = require('child_process');
const http = require('http');
const path = require('path');
const assert = require('assert');

const repoRoot = path.resolve(__dirname, '..');
const hexalBin = process.argv[2] || path.join(repoRoot, process.platform === 'win32' ? 'hexal.exe' : 'hexal');
const serverScript = path.join(repoRoot, 'exemples', 'tutoriels', '08_serveur_http.hex');

function httpRequest(port, method, urlPath, bodyObj = null) {
  return new Promise((resolve, reject) => {
    const bodyStr = bodyObj ? JSON.stringify(bodyObj) : null;
    const headers = {};
    if (bodyStr) {
      headers['Content-Type'] = 'application/json';
      headers['Content-Length'] = Buffer.byteLength(bodyStr);
    }
    const req = http.request({ hostname: '127.0.0.1', port, path: urlPath, method, headers, timeout: 5000 }, res => {
      let data = '';
      res.setEncoding('utf8');
      res.on('data', chunk => { data += chunk; });
      res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, body: data }));
    });
    req.on('error', reject);
    req.on('timeout', () => { req.destroy(new Error('HTTP timeout')); });
    if (bodyStr) req.write(bodyStr);
    req.end();
  });
}

(async () => {
  // 1. Spawn the REAL persistent HTTP server in a separate OS process on a dynamic port (--port 0)
  const srv = spawn(hexalBin, [serverScript, '--port', '0'], { cwd: repoRoot, stdio: ['ignore', 'pipe', 'pipe'] });
  let stdoutAll = '';
  let stderrAll = '';

  const port = await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error(`Serveur HTTP non démarré après 8s. stdout=${stdoutAll} stderr=${stderrAll}`)), 8000);
    srv.stdout.on('data', chunk => {
      const s = chunk.toString('utf8');
      stdoutAll += s;
      const m = stdoutAll.match(/http:\/\/127\.0\.0\.1:(\d+)/);
      if (m) {
        clearTimeout(timer);
        resolve(Number(m[1]));
      }
    });
    srv.stderr.on('data', chunk => { stderrAll += chunk.toString('utf8'); });
    srv.on('exit', code => {
      clearTimeout(timer);
      reject(new Error(`Le serveur HTTP s'est arrêté prématurément (code=${code}). stderr=${stderrAll}`));
    });
  });

  try {
    assert.ok(port > 0, 'Port dynamique valide attendu');
    assert.ok(stdoutAll.includes('HEXAL HTTP SERVER'), 'Bannière HEXAL HTTP SERVER attendue');

    // 2. Real external GET /
    const rHome = await httpRequest(port, 'GET', '/');
    assert.strictEqual(rHome.status, 200, 'GET / -> 200');
    assert.ok(rHome.body.includes('HEXAL 3.0.0'), 'HTML doit mentionner HEXAL 3.0.0');

    // 3. Real external GET /statut
    const rStat = await httpRequest(port, 'GET', '/statut');
    assert.strictEqual(rStat.status, 200, 'GET /statut -> 200');
    const jStat = JSON.parse(rStat.body);
    assert.strictEqual(jStat.serveur, 'HEXAL 3.0.0');
    assert.strictEqual(jStat.statut, 'actif');
    assert.ok(jStat.visites >= 2, 'Compteur visites incrémenté entre requêtes persistantes');

    // 4. Real external GET /api/informations
    const rInfo = await httpRequest(port, 'GET', '/api/informations');
    assert.strictEqual(rInfo.status, 200, 'GET /api/informations -> 200');
    const jInfo = JSON.parse(rInfo.body);
    assert.strictEqual(jInfo.langage, 'HEXAL');
    assert.strictEqual(jInfo.version, '3.0.0');
    assert.ok(Array.isArray(jInfo.routes) && jInfo.routes.length >= 4);

    // 5. Real external POST /api/echo with JSON body
    const rPost = await httpRequest(port, 'POST', '/api/echo', { message: 'bonjour-externe', nombre: 42 });
    assert.strictEqual(rPost.status, 201, 'POST /api/echo -> 201');
    const jPost = JSON.parse(rPost.body);
    assert.strictEqual(jPost.recu.message, 'bonjour-externe');
    assert.strictEqual(jPost.recu.nombre, 42);

    // 6. Real external GET on non-existent route -> 404
    const r404 = await httpRequest(port, 'GET', '/route-qui-nexiste-pas');
    assert.strictEqual(r404.status, 404, 'Route inexistante -> 404');

    // 7. Verify port-already-in-use French error when a 2nd server binds the same port
    const conflict = await new Promise(resolve => {
      const p2 = spawn(hexalBin, [serverScript, '--port', String(port)], { cwd: repoRoot, stdio: ['ignore', 'pipe', 'pipe'] });
      let errOut = '';
      p2.stderr.on('data', d => { errOut += d.toString('utf8'); });
      p2.stdout.on('data', d => { errOut += d.toString('utf8'); });
      p2.on('close', code => resolve({ code, errOut }));
    });
    assert.notStrictEqual(conflict.code, 0, 'Un port déjà utilisé doit provoquer un échec');
    assert.ok(conflict.errOut.includes('déjà utilisé') || conflict.errOut.includes('ErreurReseau'),
      `Message français port occupé attendu, obtenu: ${conflict.errOut}`);

    console.log(`HTTP_SERVER_EXTERNAL_OK (port=${port}, GET /, /statut, /api/informations, POST /api/echo, 404, port-occupé)`);
  } finally {
    // 8. Stop server cleanly and ensure process exits with zero residue
    const exitPromise = new Promise(resolve => {
      if (srv.exitCode !== null) return resolve(srv.exitCode);
      srv.once('exit', code => resolve(code));
    });
    srv.kill('SIGINT');
    await Promise.race([
      exitPromise,
      new Promise(r => setTimeout(() => { try { srv.kill('SIGKILL'); } catch (_) {} r(); }, 2500))
    ]);
  }
})().catch(err => {
  console.error('ECHEC TEST HTTP EXTERNE:', err);
  process.exit(1);
});
