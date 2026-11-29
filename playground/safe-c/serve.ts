// Local static server for the playground: bun serve.ts [port]. Serves clang.wasm.gz as a plain
// file (no Content-Encoding), as GitHub Pages does, so the page decompresses it itself.
const root = import.meta.dir;
const port = Number(process.argv[2] ?? 8000);
Bun.serve({
  port,
  async fetch(req) {
    let path = decodeURIComponent(new URL(req.url).pathname);
    if (path.endsWith('/')) path += 'index.html';
    if (path.includes('..')) return new Response('bad path', { status: 400 });
    const file = Bun.file(root + path);
    return (await file.exists()) ? new Response(file) : new Response('not found', { status: 404 });
  },
});
console.log(`http://localhost:${port}/`);
