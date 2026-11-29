// A float out of an integer's range is undefined when converted in C, so LLVM
// may assume '(unsigned short)1e9f' fits and drop bounds checks that use it
// (a count that was really 1e9 passed a 64 KiB buffer's check at -O2). Safe C
// saturates, as Rust's 'as' does.
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -O0 -emit-llvm -o - %s | FileCheck %s
unsigned short narrow(float f) { return (unsigned short)f; }
int to_int(double d) { return (int)d; }
// CHECK-LABEL: define {{.*}}@narrow(
// CHECK: call i16 @llvm.fptoui.sat.i16.f32(
// CHECK-NOT: = fptoui
// CHECK-LABEL: define {{.*}}@to_int(
// CHECK: call i32 @llvm.fptosi.sat.i32.f64(
// CHECK-NOT: = fptosi
