// vec.h: a growing array, made once per element type, bounds checked.
#define VEC_NAME ints
#define VEC_TYPE int
#include "vec.h"

int main(void) {
  struct ints v = {0};
  if (!ints_add(&v, 1)) { ints_free(&v); return 1; }
  int *_Nullable first = ints_at(&v, 0);  // null if there is no element 0
  if (!ints_add(&v, 2)) { ints_free(&v); return 1; }  // may move the elements
  int x = first ? *first : 0;             // error: first points into the old array
  int y = 0;
  if (ints_get(&v, 5, &y)) x += y;        // out of range: false, no read
  ints_free(&v);
  return x;
}
