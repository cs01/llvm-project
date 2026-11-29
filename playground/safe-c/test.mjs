// Compiles every example with the wasm clang in Node, using the page's own arguments (args.js),
// and checks the first error line. Needs clang.js and clang.wasm (or clang.wasm.gz) next to this
// file, or in the directory given as the first argument:
//   gh release download safe-c-playground-latest -R cs01/llvm-project -p clang.js -p clang.wasm.gz
//   node test.mjs [dir]
import { readFileSync, existsSync } from 'node:fs';
import { createRequire } from 'node:module';
import { gunzipSync } from 'node:zlib';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const dir = process.argv[2] || here;
const require = createRequire(import.meta.url);
const { compileArgs, findResourceDir } = require('./args.js');

// Expected first diagnostic line with -fsafe-c; null means it must compile with no errors.
const expected = {
  'move.c': "input.c:9:6: error: 's' is used after it was passed to 'consume' on line 8",
  'vec.c': "input.c:12:11: error: 'first' is tested after the call to 'push' on line 11",
  'use_after_free.c': "input.c:8:13: error: 'n' is used after it was freed on line 7",
  'leak.c': "input.c:7:5: error: 'p' still owns memory when the function returns; free it first, or give it away",
  'double_free.c': "input.c:6:3: error: 's' is freed after it was freed on line 5",
  'text.c': null,
  'text_stale.c': "input.c:9:3: error: 's.p' is passed to 'str_write' after the call to 'text_add' on line 8",
  'vec_std.c': "input.c:11:11: error: 'first' is tested after the call to 'ints_add' on line 10",
  'json.c': null,
};

const wasmPath = join(dir, 'clang.wasm');
const bytes = existsSync(wasmPath) ? readFileSync(wasmPath) : gunzipSync(readFileSync(wasmPath + '.gz'));
const wasmModule = await WebAssembly.compile(bytes);
const clangSrc = readFileSync(join(dir, 'clang.js'), 'utf8');
const clangPath = join(dir, 'clang.js');

// A fresh instance per compile, as the page does with one worker per compile.
function compile(code, safe) {
  return new Promise((resolve) => {
    const out = [];
    const Module = {
      noInitialRun: true,
      print: (t) => out.push(t),
      printErr: (t) => out.push(t),
      instantiateWasm(imports, done) {
        WebAssembly.instantiate(wasmModule, imports).then((inst) => done(inst, wasmModule));
        return {};
      },
    };
    let getFS;
    Module.onRuntimeInitialized = () => {
      const FS = getFS();
      FS.writeFile('input.c', code);
      let exitCode;
      try {
        exitCode = Module.callMain(compileArgs(findResourceDir(FS), safe));
      } catch (err) {
        exitCode = typeof err?.status === 'number' ? err.status : -1;
      }
      resolve({ exitCode, output: out.join('\n') });
    };
    getFS = new Function('Module', 'require', '__filename', '__dirname',
      clangSrc + '\n;return () => FS;')(Module, require, clangPath, dir);
  });
}

let failures = 0;
const firstError = (s) => s.split('\n').find((l) => /\berror:/.test(l)) ?? null;
for (const [name, want] of Object.entries(expected)) {
  const code = readFileSync(join(here, 'examples', name), 'utf8');
  const safe = await compile(code, true);
  const got = firstError(safe.output);
  const okSafe = want === null ? safe.exitCode === 0 && got === null : got === want && safe.exitCode !== 0;
  const plain = await compile(code, false);
  const okPlain = plain.exitCode === 0 && firstError(plain.output) === null;
  console.log(`${okSafe && okPlain ? 'PASS' : 'FAIL'} ${name}`);
  console.log(`  -fsafe-c (exit ${safe.exitCode}): ${got ?? 'no errors'}`);
  console.log(`  plain    (exit ${plain.exitCode}): ${firstError(plain.output) ?? 'no errors'}`);
  if (!okSafe) console.log(`  expected: ${want ?? 'no errors'}\n  output:\n${safe.output}`);
  if (!okPlain) console.log(`  plain output:\n${plain.output}`);
  if (!okSafe || !okPlain) failures++;
}
console.log(failures ? `${failures} failed` : 'all passed');
process.exitCode = failures ? 1 : 0;
