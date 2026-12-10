// simplify: fneg of a constant is the constant with its sign flipped, so what is computed
// from it folds too (-2.0 was an fneg that kept (- -2.0 - -2.0) / 5000 from folding at -O2).
// ROW: simplify
// STAGE: simplify
// CHECK-NOT: f: fneg
// CHECK-NOT: f: fdiv
// CHECK: f: , 0x1\.a36e2eb1c432dp-11
double f(int x) { return -2.0 + x * ((- -2.0 - -2.0) / 5000); }
