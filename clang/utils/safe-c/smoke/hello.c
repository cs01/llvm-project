// safecc smoke test (safe-c.yml): must build with safe-c-std and print "hello, safe c".
#include <stdio.h>
#include "text.h"
int main(void) {
  struct str t = str_trim(STR("  hello, safe c  "));
  fwrite(t.p, 1, t.len, stdout);
  putchar(10);
  return 0;
}
