/* holes/check.sh: built with plain clang standing in for Safe C (plain-cc.sh), this double free must be
   judged HOLE. macOS 26 malloc traps on it like a Safe C check would; only the panic message tells them apart. */
#include <stdlib.h>
int main(void){ void (*volatile f)(void *) = free; int *volatile q = malloc(4); f(q); f(q); return 0; }
