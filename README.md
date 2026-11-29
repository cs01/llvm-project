# Safe C

C has been around since 1972. It is simple, ubiquitous, and loved by millions. It still runs the world: operating systems, databases, browsers, embedded devices. No matter how you feel about it, it's not going away any time soon, even with AI writing all the code. It is the de facto protocol languages use to talk to each other through Foreign Function Interfaces (FFI), and the language most of the software under everything else is written in.

Despite all that, it is not a memory safe language.

So whether you love it or hate it, you must accept it. And if we must accept it, we should make it as good as we can. Let's make it memory safe. Like *really* memory safe. Without changing its DNA. This project aims to keep the spirit of C and add memory safety on par with Rust.

Safe C is a fork of Clang with one flag, `-fsafe-c`. Code it cannot prove safe does not compile, or stops at run time instead of
corrupting memory. Its type annotations (`_Owned`, `_Nullable`, `__counted_by`) are macros from one header, so the same file is
still C for any other compiler. A research preview.

**Try it:** [in the browser](https://safe-c-project.github.io/play/), or `brew install safe-c-project/tap/safe-c` and then `safecc file.c`.

## The same bug in C, Rust and Safe C

A small text editor ([Safe C](safe-c-std/programs/edit.c)), written three times. The same mistake goes into each: on Enter, keep
the old line's indent, by reading the document through a view taken before the insert. The insert can move the text, so the view
points at freed memory.

**C** compiles it, with no warning. It runs, and edits the wrong bytes. Only AddressSanitizer notices:

```c
struct str doc = text_str(&e->doc);
...
case '\n':
  replace(e, e->cursor, 0, STR("\n"));
  size_t was = line_start(doc, e->cursor - 1);
  if (doc.len > 0 && doc.p[was] == '\t')
    replace(e, e->cursor, 0, STR("\t"));
```

```
$ clang -Wall -Wextra edit.c        # no output
$ clang -fsanitize=address edit.c && ./a.out
ERROR: AddressSanitizer: heap-use-after-free
```

**Rust** rejects it:

```rust
let doc = &e.doc;
replace(e, e.cursor, 0, b"\n");
if !doc.is_empty() && doc[line_start(doc, e.cursor - 1)] == b'\t' {
```

```
error[E0502]: cannot borrow `*e` as mutable because it is also borrowed as immutable
420 |     let doc = &e.doc;
    |               ------ immutable borrow occurs here
421 |     replace(e, e.cursor, 0, b"\n");
    |     ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^ mutable borrow occurs here
422 |     if !doc.is_empty() && doc[line_start(doc, e.cursor - 1)] == b'\t' {
    |         --- immutable borrow later used here
```

**Safe C** rejects the C code as it is, for the same reason Rust does:

```
$ safecc edit.c
edit.c:336:18: error: 'doc.p' is passed to 'line_start' after the call to 'replace' on line 335
  336 |     size_t was = line_start(doc, e->cursor - 1);
edit.c:287:20: note: 'doc.p' points into what 'e' owns from here
  287 |   struct str doc = text_str(&e->doc);
edit.c:335:5: note: 'replace' may change what 'e' owns, which can move or free what 'doc.p' points to
  335 |     replace(e, e->cursor, 0, STR("\n"));
edit.c:336:18: note: get 'doc.p' again from 'e' after the call
```

The Safe C editor is 361 lines, the C one 465, the Rust one 454. No lifetimes are written: `replace` takes `struct editor *e`,
and that is enough to know it may change what `e` owns.

## More

- [Overview](safe-c-docs/overview.md): what the code looks like, results on real CVEs and NIST's Juliet suite, the standard
  library, how to adopt it, and the limits
- [Safe C for Rust programmers](safe-c-docs/for-rust-programmers.md), [rules](safe-c-docs/rules.md),
  [annotations](safe-c-docs/annotations.md), [building](safe-c-docs/building.md)
- Docs and playground: [safe-c-project.github.io](https://safe-c-project.github.io/)

Apache License v2.0 with LLVM Exceptions, like LLVM.
