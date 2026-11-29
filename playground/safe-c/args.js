// Compiler arguments for both panels. Shared by worker.js (importScripts) and test.mjs, so
// the test runs exactly what the page runs.
function compileArgs(resourceDir, safe) {
  return [
    '-fsyntax-only',
    ...(safe ? ['-fsafe-c'] : ['-include', 'safec.h']),
    '--target=wasm32-unknown-emscripten',
    // ClangIR (where the ownership checker runs) has no C++ ABI for the WebAssembly kind yet and
    // stops with "createCXXABI: C++ ABI kind" NYI. C code has no C++ ABI, so Itanium changes
    // nothing else here.
    '-fc++-abi=itanium',
    // clang wraps diagnostics at 80 columns here; the page wraps them itself.
    '-fmessage-length=0',
    '-resource-dir', resourceDir,
    '-isystem', '/include',
    '-isystem', '/include/compat',
    '-iquote', '/safe-c-std',
    'input.c',
  ];
}

// The resource dir is embedded at /lib/clang/<major version>/; the version changes with LLVM.
function findResourceDir(FS) {
  try {
    const vers = FS.readdir('/lib/clang').filter((d) => d !== '.' && d !== '..');
    if (vers.length > 0) return `/lib/clang/${vers[0]}`;
  } catch (e) {}
  return '/lib/clang/23';
}

if (typeof module !== 'undefined') module.exports = { compileArgs, findResourceDir };
