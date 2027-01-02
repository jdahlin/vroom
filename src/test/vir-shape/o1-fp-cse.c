// -O1: a floating-point multiply computed twice with its operands swapped is computed once, as
// clang's IR does at the default floating-point environment (nothing between writes memory).
// Why: llvm-test-suite Misc/mandel's z*z, whose imaginary part is a*b + b*a; 1.34x clang's
// instructions with three multiplies where clang has two.
// ROW: simplify
// LEVEL: -O1
// (arm64 makes one of the products and the sum one operation)
// TARGETS: x64
// STAGE: simplify
// COUNT: twice: = fmul: 1
double twice(double a, double b)
{
    return a * b + b * a;
}
