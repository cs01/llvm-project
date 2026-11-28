#include "text.h"
int main(void){ str_long r = str_int(STR("12x")); long v = r.ok ? r.value : 0; int e = r.ok ? 0 : (int)r.err; return e + (int)v; }
