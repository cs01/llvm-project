#include "result.h"
typedef RESULT(num, long, int) num;
static num get(int x) { if (x) return OK(num, x); return ERR(num, 1); }
int main(int argc, char **argv) { num r = get(argc - 1); switch (r.ok) { case true: return (int)r.value; } return 0; }
