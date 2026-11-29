// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/file_args.c -o /tmp/file_args
/* Files and options. */
#include "../args.h"
#include "../file.h"
#include <errno.h>
/* (exit, not return: a failed check ends the test, with whatever it holds) */
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
int main(int argc, char *__null_terminated *__counted_by(argc) argv) {
  CHECK(args_find(argc, argv, "--no") == 0 && args_value(argc, argv, "--no") == 0);
  struct text t = {0};
  CHECK(file_read("/nonexistent/x", &t) == ENOENT && t.len == 0);
  CHECK(file_read("/etc/hosts", &t) == 0 && t.len > 0);
  text_free(&t);
  CHECK(file_write("/tmp/safec_file_test", STR("hello")) == 0 && file_read("/tmp/safec_file_test", &t) == 0);
  CHECK(str_eq(text_str(&t), STR("hello")));
  text_free(&t);
  CHECK(file_write("/nonexistent/x", STR("a")) == ENOENT);
  remove("/tmp/safec_file_test");
  if (argc == 5) {
    long n = 0;
    CHECK(args_int(argc, argv, "--n", &n) == STR_OK && args_find(argc, argv, "-v") == 1 && n == 42);
    CHECK(args_value(argc, argv, "last") == 0 && args_int(argc, argv, "-v", &n) != STR_OK && args_int(argc, argv, "--none", &n) != STR_OK);
  }
  puts("ok");
  return 0;
}
