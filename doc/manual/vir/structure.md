# Structure of a VIR file

A file of VIR is called a unit. It names a target, declares what the functions refer to, and then has the functions.

```rust
vir 1
target x86_64-linux
extern @print
data @greeting align 1 = { bytes "hello\0" }
sig %s0 = (int) -> none

func @greet %s0 {
  slot $0 size 8 align 8
b0:
  v0:i64 = param 0.0
  store.8 $0, v0 align 8
  call @print %s0 (@greeting)
  ret
}
```

The first line gives the version of the format, which is 1. The second gives the target. After that, declarations and functions can come in any order, one to a line. In what `v++` prints, each function is a unit of its own.

## Names

A character in front of each name says what kind of thing it names:

| Name | Is | Example |
|---|---|---|
| `@name` | A symbol: a function or a variable | `@_Z3sumPKil` |
| `%name` | A signature | `%s0` |
| `$N` | A stack slot | `$0` |
| `!N` | A template for inline assembly | `!0` |
| `bN` | A block | `b1` |
| `vN` | A value | `v7` |

`N` can be letters, digits, `_`, and `.`. The compiler uses numbers and counts from 0 in each function. After a pass, values are numbered again, so `v5` before it and `v5` after it can be different values.

## Comments and literals

A comment starts with `;` and goes to the end of the line.

Integers are decimal or hexadecimal, and can be negative: `42`, `-1`, `0xff`. Floating-point numbers are written as C's hexadecimal floats, which are exact: `0x1.8p+1` is 3.0. For a NaN, an infinity, or a denormal, you write the bits: `bits:0x7ff8000000000000`. Strings are in double quotes, with C's escapes.

## Target

```text
target x86_64-linux
```

The target is one of `x86_64-linux`, `arm64-linux`, `arm64-darwin`, `arm64-windows`, `wasm32`, and `wasm64`. On Windows for x86-64, it's `x86_64-linux` too. It decides how arguments are passed, and which [target instructions](instructions/targets.md) are allowed. All targets store the low byte of a number first.

## Symbols and data

`extern` declares a symbol from somewhere else. `data` defines a variable with its contents, and `tdata` one that each thread has its own copy of:

```rust
vir 1
target x86_64-linux
extern @elsewhere
data @table align 8 = { i32 1, zero 4, f64 0x1.8p+1, ptr @table+8, bytes "ab\0" }
tdata @counter align 4 = { i32 0 }
```

| Item | Puts there |
|---|---|
| `TYPE CONSTANT` | A number, or for `ptr` an address |
| `zero N` | `N` bytes of 0 |
| `bytes "..."` | The bytes of the string. No 0 is added at the end |

The items follow each other without gaps, so padding has to be written as `zero`.

## Signatures and templates

`sig` describes which arguments a function takes and what it returns. [Signatures and calls](calls.md) explains the notation. `asm` holds the text of an inline assembly statement, and [`asm`](instructions/calls.md#asm) explains how it's used.

## Functions

A function has a symbol, a signature, flags, its slots, and its blocks. The first block is the entry.

| Flag | Meaning |
|---|---|
| `local` | The symbol isn't visible outside the file: `static` in C |
| `noreturn` | The function never returns |
| `nofp` | No floating-point values are allowed in it |
| `fenv` | The [floating-point environment](floating-point.md#the-floating-point-environment) matters |
| `nullinvalid` | An access at address 0 is undefined behavior |
| `personality @name` | The function can handle [exceptions](instructions/exceptions.md), with this personality routine |
| `exposure` | The `exposed` flags of the slots are complete, and the verifier checks them |

## Slots

A slot is a piece of the function's stack frame: a local variable, or a place for a temporary object. At `-O0` each variable has one. The [`promote`](../passes/promote.md) pass turns most of them into values.

```text
slot $0 size 24 align 8
```

The flags come after the size and the alignment:

| Flag | Meaning |
|---|---|
| `hint N` | The offset in the frame that the builder suggests |
| `param` | The slot is an argument that the caller put in memory |
| `exposed` | The slot's address goes somewhere else. See [Which pointer may access what](memory.md#which-pointer-may-access-what) |
| `pinned` | A debugger or `setjmp` reads the slot, so no pass turns it into values |
| `early` | The slot is written before the variable's scope begins, so it gets storage of its own |
| `array` | The slot holds an array |
| `buffer` | The slot holds a character array of eight characters or more |

With `array` and `buffer`, the stack protector knows which functions to guard. None of the flags except `param` changes what the program does.

## Debug values

With `-g`, VIR also says where a variable's value is:

```rust
sig %s = (int) -> int
func @next %s {
b0:
  v0:i64 = param 0.0
  dbg 1 = v0
  v1:i64 = add v0, 1 nsw
  dbg 1 = v1
  ret v1
}
```

From each `dbg` line on, the variable with that number has the given value. It can also be a constant, or `none` when the variable was optimized out. `dbg` isn't an instruction, and passes don't count it as a use. That's why `-g` doesn't change the code.
