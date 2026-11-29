# Safe C

**C with memory safety guarantees as strong as Rust.**

Safe C is a fork of Clang with one flag, `-fsafe-c`. Code it cannot prove safe does not compile, or stops at run time instead of
corrupting memory. Its type annotations (`_Owned`, `_Nullable`, `__counted_by`) are macros from one header, so the same file is
still C for any other compiler. A research preview.

**Try it:** [in the browser](https://safe-c-project.github.io/play/), or `brew install safe-c-project/tap/safe-c` and then `safecc file.c`.

## The same bug in C, Rust and Safe C

A small text editor ([Safe C](safe-c-std/programs/edit.c)), written three times. The same mistake goes into each: on Enter, keep
the old line's indent, by reading the document through a view taken before the insert. The insert can move the text, so the view
points at freed memory.

![C: compiles with no warning and corrupts memory](safe-c-docs/img/c.png)

![Rust: rejected with E0502](safe-c-docs/img/rust.png)

![Safe C: the same C code is rejected](safe-c-docs/img/safe-c.png)

<details><summary>The same, as text</summary>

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

</details>

The Safe C editor is 361 lines, the C one 465, the Rust one 454. No lifetimes are written: `replace` takes `struct editor *e`,
and that is enough to know it may change what `e` owns.

## More

- [Overview](safe-c-docs/overview.md): what the code looks like, results on real CVEs and NIST's Juliet suite, the standard
  library, how to adopt it, and the limits
- [Safe C for Rust programmers](safe-c-docs/for-rust-programmers.md), [rules](safe-c-docs/rules.md),
  [annotations](safe-c-docs/annotations.md), [building](safe-c-docs/building.md)
- Docs and playground: [safe-c-project.github.io](https://safe-c-project.github.io/)

Apache License v2.0 with LLVM Exceptions, like LLVM.
