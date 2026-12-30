# Floating point

VIR has `f32` and `f64`, and computes with them as IEEE 754 says: the exact result, rounded to the nearest number. A pass can't reorder a sum or leave out a rounding, unless you allow it with an option such as [`-ffast-math`](../options/fast-math.md).

## Results that aren't numbers

When arithmetic gives a NaN, its sign and its other bits aren't specified. A pass doesn't fold such a result into a constant. [`fneg`](instructions/floating-point.md#fneg), [`fabs`](instructions/floating-point.md#fabs), [`bitcast`](instructions/conversions.md#bitcast), loads, and stores keep the bits of a NaN.

## Multiply and add in one step

[`fma`](instructions/floating-point.md#fma) computes `a * b + c` with one rounding. The flag `contracted` says that the source had a multiplication and an addition, and that the compiler put them together. A pass can take such an `fma` apart again. Without the flag, the program asked for it by name.

## The floating-point environment

A program can change the rounding mode or read which exceptions have occurred. Most don't, so VIR assumes rounding to nearest, and that nobody looks at the exception flags.

In a function with the flag `fenv`, both matter. Arithmetic then counts as reading and writing the environment: it can't be removed, merged, or moved past other arithmetic or a call.

## Types that VIR doesn't have

The builder turns the other floating-point types into something else:

| C++ type | In VIR |
|---|---|
| `_Float16`, `__bf16` | An `i32` with the bits. Arithmetic is done in `f32`, and each result is rounded back. See [`hext`](instructions/conversions.md#hext) and [`htrunc`](instructions/conversions.md#htrunc) |
| `__float128`, and `long double` on arm64 Linux | 16 bytes in a slot. Arithmetic calls the runtime library |
| `long double` on x86-64 Linux | 16 bytes in a slot. Arithmetic uses the [`x87`](instructions/targets.md#x87) instruction |
