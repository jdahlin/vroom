// fold-constants: at -O0 an expression of constants is the constant it computes, as clang's
// IR builder folds it (mandel's (-START_X - START_X) / IMAGE_SIZE: a negation, a subtraction,
// a conversion and a division were run on every iteration); the local x stays in its slot.
// ROW: fold-constants
// LEVEL: -O0
// STAGE: fold-constants
// CHECK-NOT: f: fneg
// CHECK-NOT: f: fdiv
// CHECK-NOT: f: fext
// CHECK: f: , 0x1\.a36e2eb1c432dp-11
// CHECK: f: load\.4s \$0
double f(int x) { return -2.0 + x * ((- -2.0 - -2.0) / 5000) + 1.0f; }
