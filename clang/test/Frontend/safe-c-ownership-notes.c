// A "used after" error has notes: where the pointer came from, what ended it,
// and what to write instead.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _View __attribute__((annotate("safec_view")))
void free(void *_Nullable);
int *_Owned _Nullable make(void);
struct buf { int *_Owned _Nullable p; int n; };
struct _View span { const int *_Nullable p; int n; };
struct span view(const struct buf *b) { struct span s = {b->p, b->n}; return s; }
void grow(struct buf *b);
int len(struct span s);
void sink(int *_Owned _Nullable p);

// A view, then a call that may change what it points into.
int view_after_call(struct buf *b) {
  struct span s = view(b); // expected-note {{'s.p' points into what 'b' owns from here}}
  grow(b); // expected-note {{'grow' may change what 'b' owns, which can move or free what 's.p' points to}}
  return len(s); // expected-error {{'s.p' is passed to 'len' after the call to 'grow' on line 19}} \
                 // expected-note {{get 's.p' again from 'b' after the call}}
}

// A plain borrow, likewise.
int borrow_after_call(struct buf *b) {
  const int *_Nullable q = b->p; // expected-note {{'q' points into what 'b' owns from here}}
  grow(b); // expected-note {{'grow' may change what 'b' owns, which can move or free what 'q' points to}}
  return q ? *q : 0; // expected-error {{'q' is tested after the call to 'grow' on line 27}} \
                     // expected-note {{get 'q' again from 'b' after the call}}
}

int use_after_free(void) {
  int *_Owned _Nullable p = make();
  free(p); // expected-note {{'p' is freed here}}
  return p ? *p : 0; // expected-error {{'p' is tested after it was freed on line 34}}
}

int use_after_move(void) {
  int *_Owned _Nullable p = make();
  sink(p); // expected-note {{'p' is passed to 'sink' here}}
  return p ? *p : 0; // expected-error {{'p' is tested after it was passed to 'sink' on line 40}}
}
