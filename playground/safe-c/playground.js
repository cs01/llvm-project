// Safe C playground: loads clang.wasm.gz once, then compiles the editor contents twice per
// change (with -fsafe-c, and as plain C) in short-lived workers (see worker.js).
'use strict';

const $ = (id) => document.getElementById(id);
const editor = CodeEditor.create($('editor'), { tabSize: 2 });
const statusEl = $('status');
const picker = $('examples');

// --- loading -------------------------------------------------------------------------------

let wasm = null; // { module } when the browser compiled it, else { bytes }

// Until the compiler is ready, the panels show how loading is going (the status line alone
// is easy to miss, and a panel saying only 'waiting' looked stuck).
function loading(text, failed = false) {
  statusEl.textContent = text;
  for (const k of ['safe', 'plain']) {
    setVerdict(k, failed ? 'rejected' : 'pending', failed ? 'failed' : 'loading');
    $(`out-${k}`).textContent = text;
  }
}

async function loadCompiler() {
  const resp = await fetch('clang.wasm.gz');
  if (!resp.ok) throw new Error(`clang.wasm.gz: HTTP ${resp.status}`);
  const total = Number(resp.headers.get('content-length')) || 30e6;
  let got = 0;
  const mb = (n) => (n / 1e6).toFixed(1);
  const counter = new TransformStream({
    transform(chunk, ctl) {
      got += chunk.byteLength;
      loading(`downloading the compiler (once; the browser caches it): ${mb(got)} of ${mb(total)} MB`);
      ctl.enqueue(chunk);
    },
  });
  // GitHub Pages cannot serve the 107MB clang.wasm, so the page decompresses it here.
  const bytes = await new Response(
    resp.body.pipeThrough(counter).pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
  loading('preparing the compiler (a few seconds)');
  try {
    wasm = { module: await WebAssembly.compile(bytes) };
  } catch (e) {
    wasm = { bytes };
  }
}

// --- compiling -----------------------------------------------------------------------------

let generation = 0;
let running = [];

function runOnce(source, safe, gen) {
  return new Promise((resolve) => {
    const w = new Worker('worker.js');
    running.push(w);
    const finish = (r) => { w.terminate(); resolve(r); };
    w.onmessage = (e) => finish(e.data);
    w.onerror = (e) => finish({ exitCode: -1, output: `worker error: ${e.message || 'unknown'}` });
    setTimeout(() => finish({ exitCode: -1, output: 'the compiler did not answer in 60 s; this browser may not have the memory for it (try a desktop browser)' }), 60000);
    w.postMessage({ id: gen, safe, code: source,
      wasmModule: wasm.module, wasmBinary: wasm.bytes });
  });
}

async function compileNow() {
  if (!wasm) return;
  const gen = ++generation;
  running.forEach((w) => w.terminate());
  running = [];
  for (const k of ['safe', 'plain']) setVerdict(k, 'pending', 'compiling');
  statusEl.textContent = 'compiling';
  const source = editor.getValue();
  const t0 = performance.now();
  // One after the other: each clang instance reserves 256 MB, and two at once stalled phones.
  const safe = await runOnce(source, true, gen);
  if (gen !== generation) return; // a newer edit started its own compile
  show('safe', safe);
  if (editor.getValue() === source) editor.setMarkers(parseMarkers(safe.output)); // skip if edited meanwhile
  const plain = await runOnce(source, false, gen);
  if (gen !== generation) return;
  show('plain', plain);
  statusEl.textContent = `compiled in ${((performance.now() - t0) / 1000).toFixed(1)} s`;
}

let timer = 0;
function scheduleCompile() {
  clearTimeout(timer);
  timer = setTimeout(compileNow, 400);
}

// --- output --------------------------------------------------------------------------------

function esc(s) {
  return s.replace(/[&<>]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' }[c]));
}

const DIAG = /^(.*?:\d+:\d+: |)(fatal error|error|warning|note)(: .*)$/;

function render(text) {
  return text.split('\n').map((line) => {
    const m = DIAG.exec(line);
    if (!m) return esc(line);
    const kind = m[2] === 'fatal error' ? 'error' : m[2];
    const loc = m[1] ? `<span class="loc">${esc(m[1])}</span>` : '';
    return `${loc}<span class="k-${kind}">${esc(m[2])}</span>${esc(m[3])}`;
  }).join('\n');
}

// Diagnostics in the user's file only (input.c); header diagnostics have another file name.
function parseMarkers(text) {
  const out = [];
  for (const line of text.split('\n')) {
    const m = /^input\.c:(\d+):(\d+): (fatal error|error|warning|note): (.*)$/.exec(line);
    if (m) out.push({ line: +m[1], column: +m[2], severity: m[3] === 'fatal error' ? 'error' : m[3], message: m[4] });
  }
  return out;
}

function setVerdict(k, cls, text) {
  const el = $(`verdict-${k}`);
  el.className = `verdict ${cls}`;
  el.textContent = text;
}

function show(k, r) {
  const errors = r.output.split('\n').filter((l) => /^(.*?:\d+:\d+: )?(fatal )?error: /.test(l)).length;
  if (r.exitCode === 0 && errors === 0) setVerdict(k, 'accepted', 'accepted');
  else setVerdict(k, 'rejected', `rejected: ${errors || 1} error${errors === 1 ? '' : 's'}`);
  const out = r.output.trim();
  $(`out-${k}`).innerHTML = out ? render(out) : '<span class="dim">no errors, no warnings</span>';
}

// --- editor --------------------------------------------------------------------------------

// Compiling is debounced; the editor clears stale underlines itself when the text changes.
editor.onChange(scheduleCompile);

function setCode(text) {
  editor.setValue(text);
}

async function loadExample(name) {
  const resp = await fetch(`examples/${name}`);
  setCode(resp.ok ? await resp.text() : `// could not load examples/${name}\n`);
}

picker.addEventListener('change', () => {
  if (picker.value) {
    history.replaceState(null, '', location.pathname + location.search);
    loadExample(picker.value);
  }
});

// --- share links: #code=<base64url>, or #code=d.<base64url> when deflate-raw compressed ----

function toB64url(bytes) {
  let s = '';
  for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
}

function fromB64url(s) {
  const bin = atob(s.replace(/-/g, '+').replace(/_/g, '/'));
  return Uint8Array.from(bin, (c) => c.charCodeAt(0));
}

async function pipeBytes(bytes, stream) {
  return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(stream)).arrayBuffer());
}

async function encodeShare(text) {
  const raw = new TextEncoder().encode(text);
  if (typeof CompressionStream !== 'undefined') {
    try { return 'd.' + toB64url(await pipeBytes(raw, new CompressionStream('deflate-raw'))); } catch (e) {}
  }
  return toB64url(raw);
}

async function decodeShare(s) {
  if (s.startsWith('d.')) {
    return new TextDecoder().decode(await pipeBytes(fromB64url(s.slice(2)), new DecompressionStream('deflate-raw')));
  }
  return new TextDecoder().decode(fromB64url(s));
}

$('share').addEventListener('click', async () => {
  const url = `${location.origin}${location.pathname}${location.search}#code=${await encodeShare(editor.getValue())}`;
  history.replaceState(null, '', url);
  picker.value = '';
  try {
    await navigator.clipboard.writeText(url);
    statusEl.textContent = 'link copied';
  } catch (e) {
    statusEl.textContent = 'link is in the address bar';
  }
});

async function codeFromHash() {
  const m = /^#code=(.+)$/.exec(location.hash);
  if (!m) return null;
  try { return await decodeShare(m[1]); } catch (e) { return null; }
}

window.addEventListener('hashchange', async () => {
  const shared = await codeFromHash();
  if (shared !== null) { picker.value = ''; setCode(shared); }
});

// --- start ---------------------------------------------------------------------------------

(async () => {
  const shared = await codeFromHash();
  if (shared !== null) {
    picker.value = '';
    setCode(shared);
  } else {
    picker.value = 'move.c';
    await loadExample('move.c');
  }
  try {
    await loadCompiler();
    compileNow();
  } catch (e) {
    loading(`could not load the compiler: ${e.message}. It needs a recent desktop browser (Chrome, Firefox, Safari 16.4+) with about 1 GB of memory free.`, true);
  }
})();
