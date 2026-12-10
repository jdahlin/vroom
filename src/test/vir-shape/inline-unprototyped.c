// inlining: a call to a K&R definition (no prototype) whose arguments fit
// the parameters is inlined, as clang does (Dhrystone's calls are all of
// these); one with an argument too many stays a call.
// ROW: none
// FLAGS: -std=gnu89 -Wno-deprecated-non-prototype
// CHECK-NOT: use: call @add
// CHECK: extra: call @add
int add(a, c) int a; char c; { return a + c; }
int use(int n) { int s = 0; for (int i = 0; i < n; i++) s += add(i, i + 300); return s; }
int extra(int n) { int s = 0; for (int i = 0; i < n; i++) s += add(i, 1, 2); return s; }
