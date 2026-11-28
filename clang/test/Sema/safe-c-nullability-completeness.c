// Under -fsafe-c an unmarked pointer is _Nonnull, so -Wnullability-completeness has nothing to say.
// safe-c-std/args.h (assume_nonnull, char *const * parameters) warned 42 times before.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -Wnullability-completeness -I %t -verify %t/main.c
// Without -fsafe-c the same header warns (the control):
// RUN: %clang_cc1 -fsyntax-only -Wnullability-completeness -I %t %t/main.c 2>&1 | FileCheck %s --check-prefix=PLAIN
// PLAIN-COUNT-3: warning: pointer is missing a nullability type specifier

//--- h.h
#pragma clang assume_nonnull begin
int count(int n, char *const *v);
#pragma clang assume_nonnull end
int *_Nullable maybe(void);
int *always(void);

//--- main.c
// expected-no-diagnostics
#include "h.h"
