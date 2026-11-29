// An owner tested null holds nothing on that path, fields included: freeing it
// after the fields were freed on the other path is fine. Forgetting a field on
// the path where it is not null is still an error.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
#include <stdlib.h>
struct in { int *_Owned _Nullable q; };
struct v { int kind; struct in nm; };

void freed_if_set(struct v *_Owned _Nullable x) {
  if (x)
    free(_Take(x->nm.q));
  free(x);
}
void early_return(struct v *_Owned _Nullable x) {
  if (!x)
    return;
  free(_Take(x->nm.q));
  free(x);
}
void forgot_field(struct v *_Owned _Nullable x) {
  if (x)
    x->kind = 1;
  free(x); // expected-error {{'x' is freed while 'x->nm.q' may still own memory}}
}
