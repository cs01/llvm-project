// safecc smoke test (safe-c.yml): must be rejected, use after move.
#include <stdlib.h>

void consume(char *_Owned p);   // takes ownership

void f(void) {
  char *_Owned _Nullable s = malloc(16);
  if (!s) return;
  consume(s);
  s[0] = 'x';
}
