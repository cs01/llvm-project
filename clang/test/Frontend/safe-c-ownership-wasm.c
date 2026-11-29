// The ownership checker runs for WebAssembly (the browser playground compiles
// for wasm32-unknown-emscripten): ClangIR had no C++ ABI for the target, so
// every compile stopped with "createCXXABI: C++ ABI kind" not implemented.
// RUN: %clang_cc1 -triple wasm32-unknown-emscripten -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
typedef unsigned long size_t;
void *_Nullable malloc(size_t) __attribute__((alloc_size(1)));

void consume(char *_Owned p);

void f(void) {
  char *_Owned _Nullable s = malloc(16);
  if (!s) return;
  consume(s); // expected-note {{'s' is passed to 'consume' here}}
  s[0] = 'x'; // expected-error {{'s' is used after it was passed to 'consume' on line 15}}
}
