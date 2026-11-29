// A string literal passed where a library expects a string cannot be changed by
// the other arguments (under Safe C a literal is const, and writing through one
// is an error), so it is not checked for being changed during the call. glibc
// declares printf's format as a plain 'const char *', which made every
// printf("...", f()) on Linux an error.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -isystem %t/sys -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple x86_64-unknown-linux-gnu \
// RUN: -mllvm -safe-c-redeclared=false -verify %t/a.c

//--- sys/stdio.h
extern int printf(const char *__restrict __format, ...);
extern int put_n(const char *__attribute__((__terminated_by__(0))) s, int n);

//--- a.c
#include <stdio.h>
int f(void);

void literal(void) {
  printf("%d\n", f());
  put_n("abc", f());
}

// A local buffer that the other argument can reach is still checked.
int wipe(char *__attribute__((__counted_by__(n))) p, int n);
void buffer(void) {
  char b[8] = "abc";
  char *__attribute__((__counted_by__(8))) q = b;
  put_n(b, wipe(q, 8)); // expected-error {{this buffer is checked for its terminator before the call, and this argument could change it after that}}
}
