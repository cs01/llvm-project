#include <stdlib.h>

struct Vec { int *_Owned _Nullable data; int len; };

void push(struct Vec *v, int x);   // grows data with realloc

int main(void) {
  struct Vec v = {0};
  push(&v, 1);
  int *_Nullable first = v.data;
  push(&v, 2);
  int x = first ? *first : 0;
  free(_Take(v.data));
  return x;
}
