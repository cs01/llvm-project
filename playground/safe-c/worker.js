// Runs one clang invocation. The page starts a new worker per compile: LLVM registers signal
// handlers and global state in callMain, and a second callMain in the same instance is not safe.
importScripts('args.js');

// Some browsers reject resizable WebAssembly memory in TextDecoder.decode(). Emscripten decodes
// strings straight from that memory, so copy to a fixed buffer when it passes a resizable one.
(function () {
  if (typeof TextDecoder === 'undefined') return;
  const nativeDecode = TextDecoder.prototype.decode;
  TextDecoder.prototype.decode = function (input, options) {
    if (input) {
      const buffer = ArrayBuffer.isView(input) ? input.buffer : input;
      if (buffer.resizable === true || buffer.growable === true) {
        const bytes = ArrayBuffer.isView(input)
          ? new Uint8Array(buffer, input.byteOffset, input.byteLength)
          : new Uint8Array(buffer);
        input = bytes.slice();
      }
    }
    return nativeDecode.call(this, input, options);
  };
})();

self.onmessage = (e) => {
  const { wasmModule, wasmBinary, code, safe, id } = e.data;
  const out = [];
  self.Module = {
    noInitialRun: true,
    print: (t) => out.push(t),
    printErr: (t) => out.push(t),
    onRuntimeInitialized() {
      const FS = self.Module.FS || self.FS;
      try {
        FS.writeFile('input.c', code);
        const args = compileArgs(findResourceDir(FS), safe);
        let exitCode;
        try {
          exitCode = self.Module.callMain(args);
        } catch (err) {
          // exit() inside clang throws an ExitStatus; anything else is a crash.
          exitCode = typeof err?.status === 'number' ? err.status : -1;
          if (exitCode === -1) out.push(`compiler crashed: ${err?.message || err}`);
        }
        self.postMessage({ id, safe, exitCode, output: out.join('\n') });
      } catch (err) {
        self.postMessage({ id, safe, exitCode: -1, output: `worker error: ${err?.message || err}` });
      }
    },
  };
  if (wasmModule) {
    // The page compiles the wasm once and hands every worker the compiled module, so each
    // compile pays only for instantiation.
    self.Module.instantiateWasm = (imports, done) => {
      WebAssembly.instantiate(wasmModule, imports).then((inst) => done(inst, wasmModule));
      return {};
    };
  } else {
    self.Module.wasmBinary = wasmBinary;
  }
  importScripts('clang.js');
};
