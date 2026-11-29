#include "result.h"
typedef RESULT(num, long, int) num;
static num get(int x) { if (x) return OK(num, x); return ERR(num, 1); }
static num twice(int x) { long v = TRY(get(x), num); return OK(num, 2 * v); }
int main(int argc, char **argv) { num r = twice(argc - 1); long v = r.ok ? r.value : 0; int e = r.ok ? 0 : r.err; return e + (int)v; }
