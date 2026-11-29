// A view into a struct text ends when the text changes: adding may move it.
#include "text.h"

int main(void) {
  struct text t = {0};
  if (!text_add(&t, "hello", 5)) { text_free(&t); return 1; }
  struct str s = text_str(&t);      // a view of t's bytes
  if (!text_add(&t, " world", 6)) { text_free(&t); return 1; }  // may realloc them
  str_write(s, "\n", stdout);       // error: s points into the old bytes
  text_free(&t);
  return 0;
}
