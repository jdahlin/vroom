# Instructions for one target

Most of VIR works on every target. The instructions on this page name something that only one kind of processor has. Intrinsics such as `_mm256_add_epi8` become one of them, and some come from the passes that run last.

In the examples, `vi` and `vj` are `i32x4` values, `vu` and `vv` are `i64x4`, `va` is an `i32`, and `vp` is a pointer.

## x86-64

A few instructions need a processor extension, such as AVX2. You allow them with an option such as [`-march`](../../options/march.md).

Some of them have flags that the text form doesn't show, so what you see printed isn't always complete.

### x86

```text
RESULT = x86 A, B, NUMBER
```

One x86 instruction on two operands, or on `A` alone. It doesn't read or write memory. The number says which one:

| Bits | Hold |
|---|---|
| 0 to 11 | The instruction |
| 12 | Set if the number is from the table of builtins |
| 13 | Set if there's an immediate operand |
| 14 | Set if the instruction has one operand |
| 16 to 23 | The immediate operand |

```rust
v1:i32x4 = x86 vi, vj, 18
```

### x86dot

```text
RESULT = x86dot A, B, C
```

An instruction with three operands on an `i64x4` or `i64x8`. Without flags, it's `vpdpbusd`: each 32-bit lane of `A`, plus the sum of four products of bytes from `B` and `C`. With flags, it multiplies and adds, or it's a choice of lanes with a mask, or a permutation of two vectors.

```rust
v1:i64x4 = x86dot vu, vv, vv
```

### x86gather and x86gathermask

```text
RESULT = x86gather INDEXES, BASE
RESULT = x86gathermask INDEXES, BASE, MASK
```

Loads each lane from its own address: the base plus the lane of `INDEXES`, times a scale of 1, 2, 4, or 8. `x86gathermask` loads only the lanes where the mask's highest bit is 1. The others are 0.

```rust
v1:i64x4 = x86gather vu, vp
```

### x86maskload and x86maskstore

```text
RESULT = x86maskload ADDRESS, OTHER, MASK
x86maskstore ADDRESS, VALUE, MASK
```

Load or store the lanes whose bit in an integer mask is 1. After a load, the other lanes come from `OTHER`. A store doesn't write them.

```rust
v1:i64x4 = x86maskload vp, vu, va
x86maskstore vp, v1, va
```

### prefetch

```text
prefetch ADDRESS, KIND
```

Asks the processor to fetch a cache line: `__builtin_prefetch`. The kind is 0 for `prefetchnta`, 1 for `prefetcht2`, 2 for `prefetcht1`, 3 for `prefetcht0`, and 4 for `prefetchw`.

```rust
prefetch vp, 3
```

### x87

```text
x87 ADDRESS, B, NUMBER
RESULT = x87 ADDRESS, B, NUMBER
```

Arithmetic on `long double`, which has 80 bits and lives in 16 bytes of memory. The number says what to do: arithmetic on the numbers at two addresses, a conversion, or a comparison.

```rust
x87 vp, vq, 0
```

## arm64

### neon

```text
RESULT = neon A, B, WORD [into]
```

One arm64 vector instruction that only computes. The number is the instruction's 32-bit word, with 0 for the registers. If the highest bit is set, the instruction reads only `A`.

With `into`, the instruction changes its destination: `A` is what the destination holds before, and `B` is the one operand.

The operators of vector types, such as `a << b` with a vector on each side, become it when no other VIR instruction does the same. So do most intrinsics of `<arm_neon.h>` ([`arm64-asm`](../../passes/arm64-asm.md)).

### neoninto

```text
RESULT = neoninto A, B, C form NUMBER
```

One arm64 vector instruction with two operands that changes its destination, such as `mla` or `bsl`. `A` is what the destination holds before. The form is the instruction's word without the bits of its registers.

## WebAssembly

### wasm

```text
RESULT = wasm A, B, NUMBER
```

One WebAssembly instruction that only computes. The low 12 bits of the number are its row in [`vector-operators.h`](https://github.com/jdahlin/vroom/blob/main/src/arch/wasm/vector-operators.h), and bits 16 to 23 are the lane, if it needs one.

### wasmeffect

```text
RESULT = wasmeffect A, B, C row NUMBER
```

One that can stop the program, reads or writes memory, or has three operands. The row is in the second table of the same file.
