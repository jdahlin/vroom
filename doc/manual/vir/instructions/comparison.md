# Comparison and selection

A comparison gives an `i32` that's 1 if it's true, and 0 if not. [`brif`](terminators.md#brif) and `select` take any integer as a condition, and only 0 is false.

In the examples, `va` and `vb` are `i32`, `vm` is an `i64`, and `vx` and `vy` are `f64`. Where a line has only constants, the comment is its result.

## icmp

```text
RESULT:i32 = icmp.CONDITION A, B
```

Compares two integers of the same type, or two pointers.

| Condition | True if |
|---|---|
| `eq`, `ne` | Equal, not equal |
| `slt`, `sle`, `sgt`, `sge` | Less, less or equal, greater, greater or equal, as signed numbers |
| `ult`, `ule`, `ugt`, `uge` | The same, as unsigned numbers |

Pointers are compared by address, so only `eq`, `ne`, and the unsigned conditions work on them.

```rust
v1:i32 = icmp.eq vm, 0
v2:i32 = icmp.slt -1:i32, 1:i32    ; gives 1
v3:i32 = icmp.ult -1:i32, 1:i32    ; gives 0
```

## fcmp

```text
RESULT:i32 = fcmp.CONDITION A, B
```

Compares two floating-point numbers. The first letter says what happens if one is a NaN: false for `o` (ordered), and true for `u` (unordered).

| Condition | True if |
|---|---|
| `oeq` | Equal: `==` in C++ |
| `une` | Not equal, or a NaN: `!=` in C++ |
| `olt`, `ole`, `ogt`, `oge` | Less, less or equal, greater, greater or equal |
| `one` | Not equal, and no NaN |
| `uno` | At least one is a NaN |

```rust
v1:i32 = fcmp.olt vx, vy
v2:i32 = fcmp.une bits:0x7ff8000000000000:f64, 0x1p+0:f64    ; gives 1
```

## select

```text
RESULT = select CONDITION, A, B
```

`A` if the condition isn't 0, and otherwise `B`. Both are computed first, so it's not a branch. The type can be anything but `multi`, `i64x4`, and `i64x8`. A vector is chosen as a whole. To choose lane by lane, use [`vbitsel`](vectors.md#vbitsel).

```rust
v1:i32 = icmp.slt va, vb
v2:i32 = select v1, va, vb
v3:i32 = select 0:i32, 10, 20    ; gives 20
```

The [`if-conversion`](../../passes/if-conversion.md) pass makes a `select` from a small `if`.

## isconst

```text
RESULT:i32 = isconst A
```

1 if the value is a constant, for `__builtin_constant_p`. The [`simplify`](../../passes/simplify.md) pass answers 1 when it knows. The [`constant-questions`](../../passes/constant-questions.md) pass answers 0 for what's left after inlining.

```rust
v1:i32 = isconst va
v2:i32 = isconst 7:i32    ; gives 1
```
