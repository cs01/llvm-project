// Renders the README comparison images: bun compare.ts writes c.html, rust.html, safe-c.html; Chrome headless at 2x screenshots each.
// Renders three panels (C, Rust, Safe C): the same editor bug and what each toolchain says.
const css = `:root{--bg:#0d1117;--panel:#161b22;--line:#30363d;--fg:#e6edf3;--dim:#7d8590;--kw:#ff7b72;--ty:#79c0ff;--mk:#ffa657;--fn:#d2a8ff;--str:#a5d6ff;--cm:#8b949e;--err:#ff6b6b;--note:#56d4dd;--ok:#3fb950;--warn:#d29922}
*{box-sizing:border-box;margin:0}
body{width:1500px;background:var(--bg);color:var(--fg);font-family:-apple-system,"SF Pro Display",Helvetica,sans-serif;padding:36px 40px}
h1{font-size:34px;font-weight:700;margin-bottom:6px;display:flex;align-items:center;gap:14px}
.badge{font-size:18px;font-weight:700;padding:5px 12px;border-radius:7px;letter-spacing:.3px}
.bad{background:#3d1d1d;color:var(--err)}.good{background:#14301c;color:var(--ok)}
.sub{font-size:20px;color:var(--dim);margin-bottom:20px}
.p{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:20px 24px;font-family:"SF Mono",Menlo,monospace;font-size:19px;line-height:1.55;white-space:pre;margin-bottom:16px;overflow:hidden}
.lbl{font-family:-apple-system,Helvetica,sans-serif;font-size:14px;letter-spacing:1.5px;color:var(--dim);margin-bottom:10px;display:block}
.k{color:var(--kw)}.t{color:var(--ty)}.m{color:var(--mk)}.f{color:var(--fn)}.s{color:var(--str)}.c{color:var(--cm)}
.hl{background:rgba(255,107,107,.13);display:block;margin:0 -24px;padding:0 24px}
.b{font-weight:700}.e{color:var(--err);font-weight:700}.o{color:var(--note);font-weight:700}.g{color:var(--ok)}.d{color:var(--dim)}`;
const page = (h1: string, badge: string, cls: string, sub: string, file: string, code: string, cmd: string, out: string) =>
  `<!doctype html><html><head><meta charset="utf-8"><style>${css}</style></head><body>
<h1>${h1} <span class="badge ${cls}">${badge}</span></h1><div class="sub">${sub}</div>
<div class="p"><span class="lbl">${file}</span>${code}</div>
<div class="p"><span class="lbl">${cmd}</span>${out}</div></body></html>`;

const cCode = `<span class="t">struct</span> <span class="t">str</span> doc = <span class="f">text_str</span>(&amp;e-&gt;doc);   <span class="c">// a view into the editor's buffer</span>
<span class="c">...</span>
<span class="k">case</span> <span class="s">'\\n'</span>:
  <span class="f">replace</span>(e, e-&gt;cursor, 0, <span class="f">STR</span>(<span class="s">"\\n"</span>));   <span class="c">// may realloc the buffer</span>
<span class="hl">  <span class="t">size_t</span> was = <span class="f">line_start</span>(doc, e-&gt;cursor - 1);   <span class="c">// reads the old buffer</span></span>  <span class="k">if</span> (doc.len &gt; 0 &amp;&amp; doc.p[was] == <span class="s">'\\t'</span>)
    <span class="f">replace</span>(e, e-&gt;cursor, 0, <span class="f">STR</span>(<span class="s">"\\t"</span>));`;

const rsCode = `<span class="k">let</span> doc = &amp;e.doc;   <span class="c">// a view into the editor's buffer</span>
<span class="f">replace</span>(e, e.cursor, 0, <span class="s">b"\\n"</span>);   <span class="c">// may realloc the buffer</span>
<span class="hl"><span class="k">if</span> !doc.<span class="f">is_empty</span>() &amp;&amp; doc[<span class="f">line_start</span>(doc, e.cursor - 1)] == <span class="s">b'\\t'</span> {</span>    <span class="f">replace</span>(e, e.cursor, 0, <span class="s">b"\\t"</span>);
}`;

const pages: Record<string, string> = {
  c: page("C", "compiles, corrupts memory", "bad", "The same bug in a small text editor: keep the old line's indent on Enter, read through a view taken before the insert.", "edit.c", cCode,
    "$ clang -Wall -Wextra edit.c &amp;&amp; ./edit", `<span class="d">(no warnings, runs, edits the wrong bytes)</span>

<span class="d">$ clang -fsanitize=address edit.c &amp;&amp; ./edit</span>
<span class="e">ERROR: AddressSanitizer: heap-use-after-free</span> on address 0x612000000265
<span class="d">(only if a test happens to hit it)</span>`),
  rust: page("Rust", "rejected", "good", "The same bug, written the Rust way.", "main.rs", rsCode, "$ cargo build",
    `<span class="e">error[E0502]</span><span class="b">: cannot borrow \`*e\` as mutable because it is also borrowed as immutable</span>
<span class="o">   --&gt; </span>src/main.rs:421:13
<span class="o">420 |</span>     let doc = &amp;e.doc;
<span class="o">    |</span>               <span class="o">------ immutable borrow occurs here</span>
<span class="o">421 |</span>     replace(e, e.cursor, 0, b"\\n");
<span class="o">    |</span>     <span class="e">^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^ mutable borrow occurs here</span>
<span class="o">422 |</span>     if !doc.is_empty() &amp;&amp; doc[line_start(doc, e.cursor - 1)] == b'\\t' {
<span class="o">    |</span>         <span class="o">--- immutable borrow later used here</span>`),
  "safe-c": page("Safe C", "rejected", "good", "The C code above, unchanged. No lifetimes written: <code>replace</code> takes <code>struct editor *e</code>, so it may change what <code>e</code> owns.", "edit.c", cCode, "$ safecc edit.c",
    `<span class="b">edit.c:336:18: </span><span class="e">error: </span><span class="b">'doc.p' is passed to 'line_start' after the call to 'replace' on line 335</span>
<span class="d">  336 |</span>     size_t was = line_start(doc, e-&gt;cursor - 1);
<span class="b">edit.c:287:20: </span><span class="o">note: </span><span class="b">'doc.p' points into what 'e' owns from here</span>
<span class="d">  287 |</span>   struct str doc = text_str(&amp;e-&gt;doc);
<span class="b">edit.c:335:5: </span><span class="o">note: </span><span class="b">'replace' may change what 'e' owns, which can move or free what 'doc.p' points to</span>
<span class="d">  335 |</span>     replace(e, e-&gt;cursor, 0, STR("\\n"));
<span class="b">edit.c:336:18: </span><span class="o">note: </span><span class="b">get 'doc.p' again from 'e' after the call</span>`),
};
for (const [k, v] of Object.entries(pages)) await Bun.write(`${k}.html`, v);
