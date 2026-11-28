// C23: a struct defined again with the same contents is the same type, so a
// pointer to one converts to a pointer to the other ('#define Vec(T) struct
// Vec_##T {...}' written twice). Only when every field is written the same way,
// with the same marks: Clang's own check ignores '_Owned' and nullability.
// RUN: %clang_cc1 -fsyntax-only -std=c23 -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify -verify-ignore-unexpected=note %s
typedef __SIZE_TYPE__ size_t;
#define Vec(T) struct Vec_##T { size_t cap; T *_Owned _Nullable __counted_by(cap) p; size_t len; }

static size_t count(Vec(int) *v) { return v->len; }
size_t same(void) {
  Vec(int) v = {0};
  return count(&v);
}

static void owner(struct A { int *_Owned _Nullable p; } *a) { (void)a; }
void not_owner(void) {
  struct A { int *_Nullable p; } b = {0};
  owner(&b); // expected-error {{can treat memory as the wrong type}}
}

static void nonnull_field(struct B { int *p; } *b) { (void)b; }
void nullable_field(void) {
  struct B { int *_Nullable p; } b = {0};
  nonnull_field(&b); // expected-error {{can treat memory as the wrong type}}
}

static void counted(struct C { size_t n; int *__counted_by(n) p; } *c) { (void)c; }
void counted_by_other(struct C { size_t n; int *__counted_by(n + 1) p; } *c) {
  counted(c); // expected-error {{can treat memory as the wrong type}}
}

static void renamed(struct D { int x; int y; } *d) { (void)d; }
void field_names(void) {
  struct D { int y; int x; } d = {0};
  renamed(&d); // expected-error {{incompatible pointer types}}
}
