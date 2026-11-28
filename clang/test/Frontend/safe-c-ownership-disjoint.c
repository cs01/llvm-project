// Two fields of one struct own separate memory: changing one does not end what
// is borrowed from the other. A pointer that is reassigned is another struct.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
#include <stdlib.h>
struct box { int *_Owned _Nullable p; };
struct two { struct box a, b; };
struct nd { struct box a; struct nd *_Owned _Nullable next; };
void clr(struct box *_Empties b) { free(_Take(b->p)); }
int *_Nullable get(struct box *b) { return b->p; }
void both(struct two *_Empties t) { clr(&t->a); clr(&t->b); }
int mix(struct box *x, struct box *y) { clr(y); return get(x) != NULL; }
void drop(struct nd *_Owned _Nullable n) {
  if (!n) return;
  clr(&n->a);
  drop(_Take(n->next));
  free(n);
}

int other(struct two *t) {
  int *_Nullable p = get(&t->a);
  clr(&t->b);
  return p ? *p + mix(&t->a, &t->b) : 0;
}
int local(void) {
  struct two t = {0};
  int *_Nullable p = get(&t.a);
  clr(&t.b);
  int r = p ? *p : 0;
  both(&t);
  return r;
}
int same(struct two *t) {
  int *_Nullable p = get(&t->a); // expected-note {{'p' points into what 't' owns from here}}
  clr(&t->b);
  clr(&t->a); // expected-note {{'clr' may change what 't' owns, which can move or free what 'p' points to}}
  return p ? *p : 0; // expected-error {{'p' is tested after the call to 'clr'}} expected-note {{get 'p' again from 't' after the call}}
}
int whole(struct two *t) {
  int *_Nullable p = get(&t->a); // expected-note {{'p' points into what 't' owns from here}}
  clr(&t->b);
  both(t); // expected-note {{'both' may change what 't' owns, which can move or free what 'p' points to}}
  return p ? *p : 0; // expected-error {{'p' is tested after the call to 'both'}} expected-note {{get 'p' again from 't' after the call}}
}
int alias(struct two *t) {
  struct two *u = t; // expected-note {{'u' points into what 't' owns from here}}
  int *_Nullable p = get(&t->a); // expected-note {{'get' may change what 't' owns, which can move or free what 'u' points to}}
  clr(&u->a); // expected-error {{'u' is used after the call to 'get'}} expected-note {{get 'u' again from 't' after the call}}
  return p ? *p : 0;
}
int args(struct two *t) {
  return mix(&t->a, &t->a); // expected-error {{two arguments of 'mix' reach the same owner}}
}
int moved(struct nd *n) {
  struct nd *c = n;
  struct nd *_Nullable d = c->next;
  if (!d) return 0;
  c = d;
  struct box *a = &c->a; // expected-note {{'a' points into what 'n' owns from here}}
  c = n;
  drop(_Take(c->next)); // expected-note {{'_Take' may change what 'n' owns, which can move or free what 'a' points to}}
  return get(a) != NULL; // expected-error {{'a' is passed to 'get' after '_Take'}} expected-note {{get 'a' again from 'n' after '_Take'}}
}
int loop(struct nd *n) {
  struct nd *_Nullable c = n;
  struct box *_Nullable a = NULL;
  for (int i = 0; i < 2 && c; i++) {
    a = &c->a; // expected-note {{'a' points into what 'n' owns from here}}
    c = c->next;
  }
  drop(_Take(n->next)); // expected-note {{'_Take' may change what 'n' owns, which can move or free what 'a' points to}}
  return a ? get(a) != NULL : 0; // expected-error {{'a' is tested after '_Take'}} expected-note {{get 'a' again from 'n' after '_Take'}}
}
int branch(struct two *t, int k) {
  struct box *x = &t->a;
  if (k) x = &t->b;
  int *_Nullable p = get(x); // expected-note {{'p' points into what 't' owns from here}}
  clr(&t->b); // expected-note {{'clr' may change what 't' owns, which can move or free what 'p' points to}}
  return p ? *p : 0; // expected-error {{'p' is tested after the call to 'clr'}} expected-note {{get 'p' again from 't' after the call}}
}
int twice(struct two *t) {
  struct box *x = &t->a;
  clr(&t->b);
  int *_Nullable p = get(x); // expected-note {{'p' points into what 't' owns from here}}
  clr(&t->b);
  clr(x); // expected-note {{'clr' may change what 'x' owns, which can move or free what 'p' points to}}
  return p ? *p : 0; // expected-error {{'p' is tested after the call to 'clr'}} expected-note {{get 'p' again from 't' after the call}}
}
