// Random small Safe C programs for differential testing (Safe C vs ASan).
// Each program is: safe filler, then one BORROW, a KILL that may end it, and a
// USE, each possibly wrapped in control flow. A program with no real bug is
// accepted and runs clean; a hole is an accepted program that ASan flags.
// usage: bun gen.ts <seed> <out.c>     env NOKNOWN=1 drops already-known holes
const seed = Number(process.argv[2] ?? 1);
const out = process.argv[3] ?? "p.c";
let st = (Math.imul(seed, 2654435761 | 0) + 1) & 0x7fffffff;
function rnd(n: number): number {
  st = (Math.imul(st, 1103515245) + 12345) & 0x7fffffff;
  return Math.floor((st / 0x80000000) * n);
}
let lab = 0;
const pick = <T>(xs: T[]): T => xs[rnd(xs.length)];
const noKnown = !!process.env.NOKNOWN;
const lvl2 = process.env.NOKNOWN === "2"; // also drop roots found in round 2 (holes 07, 08, 11, 13, 14)

const S = ["s1", "s2"];
const idx = () => pick(["0", "1", "k", "(k^1)", "(n&1)", "(n-1)"]);
const field = () => pick(["p", "a[0]", "a[1]"]);
// lvalue for an owned slot; some go through roots the checker must resolve
function slot(): string {
  const s = pick(S);
  const f = field();
  const forms = [`${s}.${f}`, `${s}.${f}`, `${s}.a[${idx()}]`];
  if (!lvl2) forms.push(`G.${f}`, `GA[${idx()}].${f}`);
  if (!noKnown) forms.push(`e->${f}`);
  return pick(forms);
}
function baseAddr(sl: string): string {
  const m = sl.match(/^(.*?)(\.|->)(p|a\[[^\]]+\])$/)!;
  return m[2] === "->" ? m[1] : `&${m[1]}`;
}

// Ops that end a borrow of `sl` (or of everything) when the program is wrong.
function kill(sl: string): string {
  const addr = baseAddr(sl);
  const opts = [
    `free(_Take(${sl}));`,
    `{ struct S tmp = {0}; tmp.p = _Take(${sl}); free(_Take(tmp.p)); }`,
    `if (n) goto L${++lab}; free(_Take(${sl})); L${lab}: ;`,
    `{ int c = 0; while (c++ < n) { if (c == 1) continue; } free(_Take(${sl})); }`,
    `free(_Take(${sl})); ${sl} = malloc(sizeof(int));`,
    `clear2(${addr}, ${addr});`,
    `free(_Take(${slot()}));`,
    `sfree(${addr});`,
    `{ int *_Owned _Nullable o = realloc(_Take(${sl}), 128); ${sl} = o; }`,
    `if (n > 0) free(_Take(${sl}));`,
    `for (int i = 0; i < n; i++) { free(_Take(${sl})); }`,
    `swap(${addr}, &s2);`,
    `deep(3, ${addr});`,
    `cb_free(sfree, ${addr});`,
  ];
  if (!lvl2) opts.push(`drop_G(&G);`, `{ drop_G(&G); drop_G(&GA[0]); drop_G(&GA[1]); }`, `{ struct S *_Exclusive x = ${addr}; free(_Take(x->p)); free(_Take(x->a[0])); free(_Take(x->a[1])); }`);
  if (!noKnown) opts.push(`fn(${addr});`, `ops.f(${addr});`, `{ int *_Nullable *_Exclusive ps = &${sl}; free(_Take(*ps)); }`);
  return pick(opts);
}

function borrow(q: string, sl: string): string {
  const addr = baseAddr(sl);
  const opts = [
    `${q} = ${sl};`,
    `{ int *_Nullable t = ${sl}; ${q} = t; }`,
    `${q} = n > 0 ? ${sl} : &gint;`,
    `{ int *_Nullable c = ${sl}; for (int i = 0; i < 2; i++) { if (c) ${q} = c; } }`,
    `{ struct V v = {${sl}}; struct V v2 = v; ${q} = v2.p; }`,
    `{ int *_Nullable arr[2] = {${sl}, &gint}; ${q} = arr[k]; }`,
    `${q} = (sink++, ${sl});`,
    `{ struct S *c = n > 0 ? ${addr} : &s2; ${q} = c->${sl.replace(/^.*?(\.|->)/, "")}; }`,
    `{ struct S *c = ${addr}; for (int i = 0; i < 2; i++) c = ${addr}; ${q} = c->${sl.replace(/^.*?(\.|->)/, "")}; }`,
    `{ struct V v = {NULL}; v.p = ${sl}; ${q} = id_v(v).p; }`,
  ];
  // Borrows stored through another argument, and views in the heap.
  const thru = [
  ];
  if (thru.length && rnd(2)) return pick(thru);
  if (!lvl2) opts.push(`${q} = getp(${addr});`, `{ struct V v = mkview(${addr}); ${q} = v.p; }`, `${q} = first(${addr}, &s2);`);
  if (!noKnown) opts.push(`${q} = get_G(&G);`, `${q} = gA(GA);`);
  return pick(opts);
}

// A copy of a statement gets fresh label names, the same for its goto and label.
function relabel(s: string): string {
  const m = new Map<string, string>();
  return s.replace(/\b[LM]\d+\b/g, (x) => { if (!m.has(x)) m.set(x, `M${++lab}`); return m.get(x)!; });
}

function wrap(s: string, d = 0): string {
  if (d > 1) return s;
  switch (rnd(6)) {
    case 0: return `if (${pick(["n", "k == 0", "n > 0", "sink >= 0"])}) { ${wrap(s, d + 1)} }`;
    case 1: return `for (int i${d} = 0; i${d} < ${1 + rnd(2)}; i${d}++) { ${wrap(s, d + 1)} }`;
    // (the copy in 'default' gets labels of its own)
    case 2: return `switch (n) { case 1: ${wrap(s, d + 1)} break; default: ${relabel(s)} break; }`;
    case 3: return `do { ${wrap(s, d + 1)} } while (0);`;
    default: return s;
  }
}

function filler(): string {
  return pick([
    `sink += n;`,
    `if (${slot()}) sink += 1;`,
    `{ int *_Owned _Nullable z = malloc(sizeof(int)); if (z) { *z = 0x55; sink += *z; } free(z); }`,
    `if (!G.p) G.p = malloc(sizeof(int));`,
    `sp = &s${1 + rnd(2)};`,
  ]);
}

// (A tagged-union template was here: Safe C now rejects every union that holds
// pointers, so it could only produce rejected programs.)

const parts: string[] = [];
for (let i = rnd(3); i > 0; i--) parts.push(filler());
{
  const sl = slot();
  parts.push(wrap(borrow("q1", sl)));
  for (let i = rnd(2); i > 0; i--) parts.push(filler());
  parts.push(wrap(kill(sl)));
  // refill freed blocks so a stale read sees 0x77 instead of the old value
  parts.push(`{ int *_Owned _Nullable sp1 = malloc(sizeof(int)); int *_Owned _Nullable sp2 = malloc(sizeof(int)); if (sp1) *sp1 = 0x77; if (sp2) *sp2 = 0x77; free(sp1); free(sp2); }`);
  parts.push(wrap(`if (q1) { sink += *q1; *q1 = 1; }`));
}
const body = parts.join("\n  ");

const prog = `/* Marks Safe C no longer has (borrows are exclusive and results borrow from
   the first borrowed parameter by default): defined away, as in holes/check.sh. */
#define _Lifetimebound
#define _Exclusive
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
struct S { int *_Owned _Nullable p; int *_Owned _Nullable a[2]; int v; };
struct _View V { int *_Nullable p; };
static _Thread_local int gint = 7;
static _Thread_local int sink;
static int *_Nullable get_G(struct S *g) { return g->p; }
static int *_Nullable gA(struct S *__counted_by(2) ga) { return ga[0].p; }
static void drop_G(struct S *_Empties g) { free(_Take(g->p)); free(_Take(g->a[0])); free(_Take(g->a[1])); }
static int *_Nullable getp(struct S *s _Lifetimebound) { return s->p; }
static int *_Nullable first(struct S *a _Lifetimebound, struct S *b) { (void)b; return a->p; }
static void sfree(struct S *_Empties s) { free(_Take(s->p)); free(_Take(s->a[0])); free(_Take(s->a[1])); }
static void deep(int d, struct S *_Exclusive s) { if (d == 0) sfree(s); else deep(d - 1, s); }
static void cb_free(void (*f)(struct S *_Empties), struct S *_Exclusive s) { f(s); }
static void swap(struct S *_Exclusive a, struct S *_Exclusive b) { int *_Owned _Nullable t = _Take(a->p); a->p = _Take(b->p); b->p = t; free(_Take(b->p)); }
static struct V id_v(struct V v _Lifetimebound) { return v; }
static void clear2(struct S *_Exclusive a, struct S *_Exclusive b) { (void)b; free(_Take(a->p)); free(_Take(a->a[0])); free(_Take(a->a[1])); }
static struct V mkview(struct S *s _Lifetimebound) { struct V v = {s->p}; return v; }
struct Ops { void (*f)(struct S *_Empties); };
static void fill(struct S *_Exclusive s) { free(_Take(s->p)); free(_Take(s->a[0])); free(_Take(s->a[1])); s->p = malloc(sizeof(int)); s->a[0] = malloc(sizeof(int)); s->a[1] = malloc(sizeof(int)); if (s->p) *s->p = 1; }
int main(int argc, char **argv) {
  (void)argv;
  int k = argc - 1, n = argc;
  struct S s1 = {0}, s2 = {0}, G = {0}, GA[2] = {{0}}; /* main owns them: globals may not hold pointers */
  fill(&s1); fill(&s2); fill(&G); fill(&GA[0]); fill(&GA[1]);
  struct S *sp = &s1;
  struct S *_Exclusive e = &s1;
  void (*fn)(struct S *_Empties) = sfree;
  struct Ops ops = {sfree};
  int *_Nullable q1 = NULL;
  int *_Nullable __single oq = NULL;
  ${body}
  sfree(&s1); sfree(&s2); drop_G(&G); drop_G(&GA[0]); drop_G(&GA[1]);
  (void)oq;
  (void)q1; (void)e; (void)fn; (void)ops; (void)sp;
  printf("%d\\n", sink);
  return 0;
}
`;
await Bun.write(out, prog);
