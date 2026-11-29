// Structs are known by their own definition, not their name: two functions can
// each define a different 'struct A' (CIR calls the second "A.0"), a struct can
// be defined in a parameter list, and C23 lets one struct be defined twice.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -std=c23 -fsyntax-only -Xclang -verify %s
// RUN: %clang -fsafe-c -std=c23 -fsyntax-only -DPARAM -Xclang -verify=param %s
#include <stdlib.h>

// The owner in this 'struct A' is checked as one, though a later 'struct A'
// has none (before, the later one stood for both, and this compiled).
int copies_owner(void) {
  struct A { int *_Owned _Nullable p; } z = {0};
  z.p = malloc(sizeof(int));
  struct A w = z; // expected-error {{this copies bytes that hold owners}}
  free(_Take(z.p));
  free(_Take(w.p));
  return 0;
}
void plain(void) {
  struct A { long x; } y = {0};
  (void)y;
}

// A struct defined in a parameter list has the same field rules (alone: a
// field error stops the check before ownership).
#ifdef PARAM
void param(struct P { int *p; } *x) { (void)x; } // param-error {{'p' stores a borrow}}
#endif

// C23: 'Vec(int)' written twice is one type.
#define Vec(T) struct Vec_##T { size_t cap; T *_Owned _Nullable __counted_by(cap) p; size_t len; }
static void vec_free(Vec(int) *_Empties v) { free(_Take(v->p)); v->len = 0; }
int vec_twice(void) {
  Vec(int) v = {0};
  vec_free(&v);
  return 0;
}
