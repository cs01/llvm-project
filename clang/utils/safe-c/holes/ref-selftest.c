/* holes/check.sh: the reference build (../ref-flags) must report this read past the end, at -O0 and -O1.
   A sanitizer that traps without a report (local-bounds) would make every judge see no error. */
static int get(const int *p, int i) { return p[i]; }
int main(int argc, char **argv) {
  (void)argv;
  int a[3] = {1, 2, 3};
  return get(a, argc + 2);
}
