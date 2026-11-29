// A global initializer ClangIR cannot build is an error, not a crash (it went
// on with no initializer).
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify %s
static int g4[4];
struct B { int n; int *_Static __counted_by(n) p; };
static struct B gb = {4, g4}; // expected-error {{Safe C cannot check this yet}}
int main(void) { return gb.p[0]; }
