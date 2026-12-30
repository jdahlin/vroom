# Types and constants

Each value in VIR has one of a few types. They say how many bits there are and which registers they go in, and nothing about signs or structures.

## Types

| Type | Is |
|---|---|
| `i32`, `i64` | An integer of 32 or 64 bits |
| `f32`, `f64` | An IEEE floating-point number: `float` and `double` |
| `ptr` | An address, 64 bits |
| `f32x4`, `f64x2` | A 128-bit vector of floating-point numbers |
| `i32x4`, `i64x2`, `i16x8` | A 128-bit vector of integers |
| `i64x4` | A 256-bit vector, on x86-64 with AVX2 |
| `i64x8` | A 512-bit vector, on x86-64 with AVX-512BW |
| `externref` | A reference to an object of the host, on WebAssembly |

Two more words appear where a type goes. `multi` is the result of an instruction with several results, which you take apart with [`proj`](instructions/calls.md#proj). An instruction without a result has no type in the text. The compiler calls that `void`.

### Integers

Integers have no sign. An instruction where it matters says which kind it means: `sdiv` divides signed numbers, and `udiv` unsigned ones.

There are no types of 8 or 16 bits. A `char` or a `short` is in an `i32`, [loads and stores](instructions/memory.md) say how many bytes they move, and [`ext`](instructions/conversions.md#ext) cuts a value to its width. A `bool` is an `i32` too.

`__int128` has no type either. The builder makes two `i64` values of it, and calls the runtime library to divide.

### Pointers

A `ptr` is an address that also belongs to an object. You can move it with `ptradd` and compare it, but not add two of them. To treat the address as a number, convert it with `p2i`. [Memory and pointers](memory.md) explains why the difference matters.

### Vectors

The number after the `x` is how many lanes there are. Lane 0 is at the lowest address in memory. [Vectors](instructions/vectors.md) lists what you can do with each type.

### Structures and arrays

VIR has none. A structure is a slot or other memory, and code reads its members with an offset from its address. A pass such as [`promote`](../passes/promote.md) can turn the members into values of their own.

## Constants

You write a constant where an instruction takes an operand:

```rust
v1:i64 = add vm, 10
v2:f64 = fmul vx, 0x1p-1
store.8 vp, @table+8:ptr align 8
```

| Constant | Is |
|---|---|
| `10`, `-1`, `0xff` | An integer, or an address if the type is `ptr` |
| `0x1.8p+1`, `bits:0x3` | A floating-point number |
| `@name`, `@name+8` | The address of a symbol, with an offset |
| `$0`, `$0+8` | The address of a slot, with an offset |
| `&b3` | The address of a block, for [`ibr`](instructions/terminators.md#ibr) |

Most of the time, the instruction decides the constant's type. Where it doesn't, the constant has a type after it:

```rust
store.4 vp, 7:i32 align 4
v1:i32 = icmp.eq 1:i32, 2:i32
```

This is necessary for the value of a `store`, the arguments of a call, the values of a `ret`, conditions, conversions, and comparisons of two constants.

Inside the compiler, each constant is an instruction too: `iconst`, `fconst`, `symaddr`, `slotaddr`, or `labeladdr`. They're kept apart from the blocks, each one only once, so using a constant twice costs nothing. The printer never shows them as instructions.

## Every value has definite bits

VIR has no undefined values. Where C++ leaves a value undetermined, the builder uses 0. Memory that nobody has written holds some bytes, and you can't know which. Once you've loaded them, everyone who uses the loaded value sees the same one.
