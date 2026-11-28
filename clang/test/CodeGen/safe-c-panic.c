// A failed run-time check under -fsafe-c prints where and why, then traps (a
// Rust-style panic): __safec_panic is emitted into the module, flushes stdio,
// writes the message to stderr, and ends in llvm.trap (SIGTRAP, not abort).
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -O0 -debug-info-kind=line-tables-only \
// RUN:   -emit-llvm -o - %s | FileCheck %s
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -O0 -emit-llvm -o - %s \
// RUN:   | FileCheck %s --check-prefix=NODEBUG
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -O0 -emit-llvm \
// RUN:   -mllvm -safec-panic-messages=false -o - %s | FileCheck %s --check-prefix=BARE

// CHECK: @safec.panic{{.*}} = {{.*}}c"panicked at {{.*}}safe-c-panic.c:[[@LINE+5]]:{{[0-9]+}}:\0ABounds check failed: indexing above upper bound in 'p[i]'\0A\00"
// NODEBUG: c"panicked in 'get' (build with -g for the line):\0ABounds check failed: indexing above upper bound in 'p[i]'\0A\00"
// CHECK-LABEL: define {{.*}} @get(
// CHECK: call void @__safec_panic(ptr {{.*}}@safec.panic{{.*}}, i64 {{[0-9]+}})
// CHECK-NEXT: unreachable
int get(const int *__counted_by(n) p, int n, int i) { return p[i]; }

// CHECK-LABEL: define linkonce_odr hidden void @__safec_panic(ptr %0, i64 %1)
// CHECK: call i32 @fflush(ptr null)
// CHECK: call i64 @write(i32 2, ptr %0, i64 %1)
// CHECK: call void @llvm.trap()
// CHECK-NEXT: unreachable

// BARE-NOT: __safec_panic
// BARE: call void @llvm.ubsantrap
