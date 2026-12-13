const cp = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const hexalExe = path.resolve(__dirname, '..', 'hexal.exe');
if (!fs.existsSync(hexalExe)) {
  console.error('hexal.exe introuvable:', hexalExe);
  process.exit(1);
}

const tmpFile = path.join(os.tmpdir(), 'hexal_dap_test_' + Date.now() + '.hex');
fs.writeFileSync(tmpFile, [
  'fonction doubler(n: entier) -> entier',
  '    variable res: entier = n * 2',
  '    retourner res',
  'fin',
  'variable x: entier = 21',
  'variable y: entier = doubler(x)',
  'afficher("DAP_OUT=", y)'
].join('\n'), 'utf8');

const proc = cp.spawn(hexalExe, ['dap'], { stdio: ['pipe', 'pipe', 'pipe'] });
let buf = Buffer.alloc(0);
let seq = 1;
const waiters = [];

function send(command, args = {}) {
  const msg = { seq: seq++, type: 'request', command, arguments: args };
  const body = Buffer.from(JSON.stringify(msg), 'utf8');
  const hdr = Buffer.from(`Content-Length: ${body.length}\r\n\r\n`, 'ascii');
  proc.stdin.write(Buffer.concat([hdr, body]));
  return msg.seq;
}

function waitFor(pred, label, timeoutMs = 6000) {
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error('Timeout en attendant: ' + label)), timeoutMs);
    waiters.push({ pred, resolve: m => { clearTimeout(timer); resolve(m); } });
  });
}

proc.stdout.on('data', chunk => {
  buf = Buffer.concat([buf, chunk]);
  while (true) {
    const sep = buf.indexOf('\r\n\r\n');
    if (sep < 0) break;
    const hdr = buf.slice(0, sep).toString('ascii');
    const m = hdr.match(/Content-Length:\s*(\d+)/i);
    if (!m) { buf = buf.slice(sep + 4); continue; }
    const len = Number(m[1]);
    if (buf.length < sep + 4 + len) break;
    const json = JSON.parse(buf.slice(sep + 4, sep + 4 + len).toString('utf8'));
    buf = buf.slice(sep + 4 + len);
    for (let i = 0; i < waiters.length; i++) {
      if (waiters[i].pred(json)) {
        const w = waiters.splice(i, 1)[0];
        w.resolve(json);
        break;
      }
    }
  }
});

(async () => {
  try {
    const initSeq = send('initialize', { adapterID: 'hexal', linesStartAt1: true, columnsStartAt1: true });
    const initResp = await waitFor(m => m.type === 'response' && m.request_seq === initSeq, 'initialize');
    if (!initResp.success) throw new Error('initialize failed');

    const launchSeq = send('launch', { program: tmpFile, stopOnEntry: false });
    const launchResp = await waitFor(m => m.type === 'response' && m.request_seq === launchSeq, 'launch');
    if (!launchResp.success) throw new Error('launch failed: ' + launchResp.message);

    // Set breakpoint at line 3 (inside doubler, right after res = n * 2)
    const bpSeq = send('setBreakpoints', { source: { path: tmpFile }, breakpoints: [{ line: 3 }] });
    const bpResp = await waitFor(m => m.type === 'response' && m.request_seq === bpSeq, 'setBreakpoints');
    if (!bpResp.success || !bpResp.body.breakpoints[0].verified) throw new Error('breakpoint not verified');

    const stoppedP = waitFor(m => m.type === 'event' && m.event === 'stopped', 'stopped at breakpoint');
    send('configurationDone', {});
    const stopped = await stoppedP;
    if (stopped.body.reason !== 'breakpoint') throw new Error('Expected breakpoint stop, got ' + stopped.body.reason);

    // Inspect call stack
    const stSeq = send('stackTrace', { threadId: 1 });
    const stResp = await waitFor(m => m.type === 'response' && m.request_seq === stSeq, 'stackTrace');
    const frames = stResp.body.stackFrames;
    if (frames.length < 2 || frames[0].name !== 'doubler' || frames[0].line !== 3) {
      throw new Error('Unexpected stackFrames: ' + JSON.stringify(frames));
    }

    // Inspect local variables of `doubler`
    const scSeq = send('scopes', { frameId: frames[0].id });
    const scResp = await waitFor(m => m.type === 'response' && m.request_seq === scSeq, 'scopes');
    const locRef = scResp.body.scopes[0].variablesReference;

    const varSeq = send('variables', { variablesReference: locRef });
    const varResp = await waitFor(m => m.type === 'response' && m.request_seq === varSeq, 'variables');
    const vars = Object.fromEntries(varResp.body.variables.map(v => [v.name, v.value]));
    if (vars.n !== '21' || vars.res !== '42') {
      throw new Error('Unexpected local variables: ' + JSON.stringify(vars));
    }

    // Evaluate expression
    const evSeq = send('evaluate', { expression: 'res', frameId: frames[0].id });
    const evResp = await waitFor(m => m.type === 'response' && m.request_seq === evSeq, 'evaluate');
    if (evResp.body.result !== '42') throw new Error('Unexpected evaluate result: ' + evResp.body.result);

    // Continue to completion
    const termP = waitFor(m => m.type === 'event' && m.event === 'terminated', 'terminated');
    send('continue', { threadId: 1 });
    await termP;

    send('disconnect', {});
    proc.kill();
    try { fs.unlinkSync(tmpFile); } catch (_) {}
    console.log('Tests DAP HEXAL 2.0 : TOUS RÉUSSIS (breakpoints, stackTrace, variables locales n=21/res=42, evaluate, continue) !');
    process.exit(0);
  } catch (err) {
    console.error('Échec test DAP:', err.message);
    proc.kill();
    try { fs.unlinkSync(tmpFile); } catch (_) {}
    process.exit(1);
  }
})();
