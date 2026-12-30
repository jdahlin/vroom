# Signatures and calls

A signature says how arguments and results travel between a caller and a function: which are in integer registers, which in floating-point registers, and which in memory. The C and C++ types are already gone at this point.

```rust
extern @hypot
sig %s0 = (f64, f64) -> f64

func @length %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 1.0
  v2:f64 = call @hypot %s0 (v0, v1)
  ret v2
}
```

A [`call`](instructions/calls.md#call) names the signature after the function. In the function itself, [`param`](instructions/calls.md#param) instructions give the arguments, and [`ret`](instructions/terminators.md#ret) hands back the results.

## Arguments

Each argument is a group. Most have one part, and a small structure can have several:

| Written | Means | In the call |
|---|---|---|
| `int` | One integer register | An `i64` or a `ptr` |
| `int 4` | The same, for an integer of 4 bytes. What's in the upper half of the register is unknown. `int 1` and `int 2` are written the same way | An `i64` |
| `f32`, `f64` | One floating-point register | An `f32` or `f64` |
| `v128`, `v256`, `v512` | One vector register | A vector |
| `int:f64` | Two registers, for a structure passed in parts | One value for each part |
| `mem 24 align 8` | 24 bytes in memory, copied by the caller | A `ptr` to the bytes |
| `empty` | Nothing, for an empty structure | Nothing |
| `...` | Variable arguments follow | The rest of the arguments |

An argument of a narrow type is extended to 64 bits. `int` for a pointer is the same as `int` for a number.

Three less common forms exist. `pad:int` skips a register that the structure's first word would have used. `simd:v128` is a vector that WebAssembly passes as one. `externref` is a reference to an object of the host.

## Results

A result is written like an argument, after `->`. `none` means there's no result. `sret` means that the result is too large for registers. The caller then passes the address of memory for it in front of the other arguments:

```rust
sig %s = (int) -> sret

func @make %s {
b0:
  v0:i64 = param 0.0
  v1:ptr = param 0xffff.0
  store.8 v1, v0 align 8
  v2:ptr = ptradd v1, 8
  store.8 v2, 0:i64 align 8
  ret
}

func @use %s {
  slot $0 size 16 align 8
b0:
  v0:i64 = param 0.0
  v1:ptr = param 0xffff.0
  call @make %s ($0, v0)
  memcpy v1, $0, 16 align 8 align 8
  ret
}
```

In the function, the address is the parameter with the group number `0xffff`.

If the result has several parts, the call gives a `multi`, and [`proj`](instructions/calls.md#proj) takes out each part.

## Where each argument goes

The signature gives the kind of register, and the target assigns the number, in order. For `(int, f64, int)` on x86-64 Linux, that's `rdi`, `xmm0`, and `rsi`. When the registers run out, the rest goes on the stack. This happens in the code generator, the same way for the caller and the function, so VIR never mentions a register by name.

## Variable arguments

A signature with `...` belongs to a function such as `printf`. The call itself has a signature with all the arguments that this call passes. In the function, [`va_start`](instructions/calls.md#va_start) and [`va_arg`](instructions/calls.md#va_arg) read them.
