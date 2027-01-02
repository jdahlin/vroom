# Calls and arguments

These instructions pass values into and out of functions. [Signatures and calls](../calls.md) explains the signatures that they name.


## param

```text
RESULT = param GROUP.PART
```

An argument of this function. The first number is the argument, and the second is the part, both counted from 0. For an argument in memory, you get the address of its bytes. `param 0xffff.0` is the address for a result in memory. It can only be in the entry block.

| Flag | Says |
|---|---|
| `byte`, `half` | The caller extended this argument of 1 or 2 bytes to 32 bits, with zeros |
| `signed` | Together with one of those: extended with the sign |
| `nonnull` | The pointer isn't null, because it's a reference in C++ |
| `readable 24` | The 24 bytes at the pointer can be read anywhere in the function, because it's a reference to an object of that size, or `this` |
| `align N` | The pointer is a multiple of `N` |

```rust
sig %s = (int, int:f64) -> f64
func @second_part %s {
b0:
  v0:ptr = param 0.0 nonnull align 8
  v1:f64 = param 1.1
  ret v1
}
```

## call

```text
call FUNCTION SIGNATURE (ARGUMENT, ...)
RESULT = call FUNCTION SIGNATURE (ARGUMENT, ...)
```

Calls a function. `FUNCTION` is a symbol, or a pointer for an indirect call. A call can do anything to exposed memory, and doesn't have to return, unless a flag says otherwise:

| Flag | Says |
|---|---|
| `noreturn` | The function doesn't return. A `trap` follows |
| `pure` | It returns, and doesn't write memory |
| `const` | It returns, and doesn't read memory either |
| `musttail` | The call replaces this function's frame, and the function returns what it returns |
| `allocation` | It comes from `new` or `delete`, so a pair of them may be left out |

```rust
extern @strlen
extern @abort
sig %s = (int) -> int
sig %v = () -> none
func @checked %s {
b0:
  v0:ptr = param 0.0
  v1:i32 = icmp.eq v0, 0
  brif v1, b1, b2
b1:
  call @abort %v () noreturn
  trap
b2:
  v2:i64 = call @strlen %s (v0) pure
  ret v2
}
```

If the function may throw and this one has something to do then, it's an [`invoke`](exceptions.md#invoke) instead.

## proj

```text
RESULT = proj VALUE, NUMBER
```

Takes one result out of a `multi`.

```rust
extern @divide
sig %s = (int, int) -> int:int
func @remainder %s {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:multi = call @divide %s (v0, v1)
  v3:i64 = proj v2, 0
  v4:i64 = proj v2, 1
  ret v4, v3
}
```

## va_start

```text
va_start LIST
```

Prepares the `va_list` at an address, to read this function's variable arguments. The function's signature must have `...`.

## va_arg

```text
RESULT:ptr = va_arg LIST, GROUP
```

Gives the address of the next variable argument and moves the list on. The group is written as in a signature.

```rust
sig %v = (int, ...) -> int
func @first %v {
  slot $0 size 24 align 8
b0:
  va_start $0
  v0:ptr = va_arg $0, int
  v1:i64 = load.8u v0 align 8
  ret v1
}
```

## asm

```text
asm TEMPLATE outs(NUMBER, ...) ins(NUMBER VALUE, ...)
RESULT = asm TEMPLATE outs(NUMBER, ...) ins(NUMBER VALUE, ...)
```

An inline assembly statement. The template is declared at the top of the unit, with the text, the constraints of the operands, and what the assembly overwrites. The numbers say which operand of the template a result or a value belongs to.

```rust
asm !0 "addl $1, $0" outs("=r") ins("r") clobber("cc")
sig %s = (int) -> int
func @inline %s {
b0:
  v0:i64 = param 0.0
  v1:i64 = asm !0 outs(0) ins(1 v0)
  ret v1
}
```

With several results, it gives a `multi`. An operand in memory is a `ptr` among the inputs. No pass removes or copies an `asm`. If it names `memory` in the clobbers, or has an operand in memory, it counts as reading and writing everything exposed.
