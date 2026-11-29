// A local struct or array holding a pointer is zero filled at its declaration, and the
// ownership check counts on its owners starting empty. A jump past the
// declaration leaves stale bytes, which 'free(_Take(s.p))' would free, so
// under -fsafe-c no jump may pass one (C itself allows it).
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s
void free(void *_Owned _Nullable);
struct S { int *_Owned _Nullable p; };
struct N { int n; };

void before_first_case(int k) {
  switch (k) {
    struct S s; // expected-note 2 {{jump bypasses initialization}}
  case 1: // expected-error {{cannot jump from switch statement to this case label}}
    break;
  case 2: // expected-error {{cannot jump from switch statement to this case label}}
    free(_Take(s.p));
    break;
  }
}
void initialized_in_case(int k) {
  switch (k) {
  case 1:;
    struct S s = {0}; // expected-note {{jump bypasses initialization}}
    (void)s;
  case 2: // expected-error {{cannot jump from switch statement to this case label}}
    break;
  }
}
void goto_forward(void) {
  goto out; // expected-error {{cannot jump from this goto statement to its label}}
  struct S s = {0}; // expected-note {{jump bypasses initialization}}
  (void)s;
out:
  return;
}
void owner_array(int k) {
  switch (k) {
    int *_Owned _Nullable a[2]; // expected-note {{jump bypasses initialization}}
  case 1: // expected-error {{cannot jump from switch statement to this case label}}
    free(_Take(a[1]));
    break;
  }
}
// These are fine: no pointers, or the declaration is not jumped over.
void plain_data(int k) {
  switch (k) {
    struct N n;
  case 1:
    (void)n;
    break;
  }
}
void in_braces(int k) {
  struct S t = {0};
  switch (k) {
  case 1: {
    struct S s = {0};
    (void)s;
    break;
  }
  case 2:
    (void)t;
    break;
  }
}
