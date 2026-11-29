#include "result.h"
typedef RESULT(num, long, int) num;
static num get(int x) { if (x) return OK(num, x); return ERR(num, 1); }
int main(int argc, char **argv) { num r = get(argc - 1); if (r.ok) return 0; return (int)r.value; }
