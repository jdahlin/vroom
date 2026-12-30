# Stack and system

These instructions work on the stack, the registers, or the processor itself. Most come from a builtin function with nearly the same name.

In the examples, `vm` is an `i64` and `vp` is a pointer.

## alloca

```text
RESULT:ptr = alloca SIZE
```

Takes memory from the stack, rounded up to a multiple of 16 bytes. It's freed when the function returns, or by a `stackrestore`. Arrays of variable length use it too.

```rust
v1:ptr = alloca vm
```

## stacksave and stackrestore

```text
RESULT:ptr = stacksave
stackrestore SAVED
```

`stacksave` gives the stack pointer. `stackrestore` puts it back, and frees what `alloca` took in between. The builder places them around a scope with an array of variable length.

```rust
v1:ptr = stacksave
v2:ptr = alloca vm
stackrestore v1
```

## frameaddr and retaddr

```text
RESULT:ptr = frameaddr LEVEL
RESULT:ptr = retaddr LEVEL
```

The frame address and the return address: `__builtin_frame_address` and `__builtin_return_address`. Level 0 is this function, 1 its caller, and so on.

```rust
v1:ptr = retaddr 0
```

## setjmp

```text
RESULT:i32 = setjmp BUFFER
```

`__builtin_setjmp`: saves where the program is in the buffer and gives 0. If `longjmp` comes back to it, it gives 1. Registers don't survive that, so a function that uses `setjmp` keeps its variables in slots.

```rust
v1:i32 = setjmp vp
```

The `setjmp` of the C library is an ordinary call.

## longjmp

```text
longjmp BUFFER
```

`__builtin_longjmp`: goes back to where `setjmp` saved the buffer. It's a [terminator](terminators.md).

```rust
longjmp vp
```

## barrier

```text
barrier
barrier KIND
```

Counts as reading and writing all exposed memory, so nothing moves past it. By itself it's no machine code: `asm("" : : : "memory")`. With a kind, it's also one instruction: `int3`, `ud2`, `pause`, or `nop`.

```rust
barrier
barrier pause
```

For memory shared between threads, use [`afence`](atomics.md#afence).

## debugtrap

```text
debugtrap NUMBER
```

A breakpoint. A debugger stops here, and the program can go on afterwards. The builtin `__builtin_debugtrap` uses the number `0xf000`. On x86-64, the instruction is `int3`.

```rust
debugtrap 0xf000
```

## fpcontrol

```text
RESULT:i64 = fpcontrol
```

The floating-point control register on arm64. `__builtin_flt_rounds` reads the rounding mode from it.

```rust
v1:i64 = fpcontrol
```

## hint

```text
hint NUMBER
```

An arm64 hint or barrier instruction, given as its machine code. The builtins from `__builtin_arm_nop` to `__builtin_arm_dsb` use it.

```rust
hint 0xd503201f
```

## nop

Does nothing. Passes use it for an instruction that they remove, and it's gone when the pass is done. You never see it in a printed function.
