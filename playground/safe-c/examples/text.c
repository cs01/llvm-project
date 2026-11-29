#include "text.h"

int main(void) {
  struct str s = str_trim(STR("  hi  "));
  fwrite(s.p, 1, s.len, stdout);
  fputc('\n', stdout);
  return 0;
}
