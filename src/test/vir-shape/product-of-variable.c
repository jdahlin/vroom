// (x * a + b) * c is x * (a * c) + b * c where the sum is read once.  It went
// through a variable here: the extension of its load, which nothing reads any
// more, counted as a second reader (vir/pass/simplify: conversion_release).
// ROW: none
// TARGETS: x64 a64
// STAGE: redundant-extensions
// CHECK: once: mul \S+, 55
// CHECK-NOT: once: mul \S+, 11
// CHECK: twice: mul \S+, 11
int once(int x)
{
    int t = x * 5 + 7;
    return t * 11;
}
int twice(int x)
{
    int t = x * 5 + 7;
    return (t * 11) ^ t;
}
