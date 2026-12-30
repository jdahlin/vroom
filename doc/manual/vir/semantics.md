# Undefined behavior and optimization

A pass may change a function in any way that a correct program can't notice. This page says what a program must not do, and what counts as noticing.

## Undefined behavior

If a program does something undefined, anything can happen from that point on. In VIR, these are undefined:

- To divide by 0, with `sdiv`, `udiv`, `srem`, or `urem`.
- To break a promise that a flag makes, such as `nsw`.
- To convert a NaN, or a number that's too large, to an integer with `f2s` or `f2u`.
- To access memory outside the object that a pointer belongs to, or an object that no longer exists.
- To copy between ranges that partly overlap with `memcpy`.
- To jump to an address that isn't in the list of an `ibr`.
- To access address 0 in a function with the flag `nullinvalid`.
- To reach a `trap` marked `unreachable`.

It's undefined at once, when the instruction runs. There's no value that carries the problem along until someone uses it, as `poison` does in LLVM.

## Flags that promise something

Some instructions have a flag that says what the source language guarantees:

| Flag | On | Promises |
|---|---|---|
| `nsw` | `add`, `sub`, `mul`, `neg`, `shl` | The result, as a signed number, doesn't overflow |
| `nuw` | `add`, `sub`, `mul`, `neg`, `shl` | The result, as an unsigned number, doesn't overflow |
| `exact` | `sdiv`, `udiv`, `lshr`, `ashr` | There's no remainder, and no 1 bit is shifted out |
| `nz` | `clz`, `ctz` | The operand isn't 0 |

Signed arithmetic in C and C++ has `nsw`, because overflow is undefined there. With [`-fwrapv`](../options/wrapv.md) it doesn't. A pass uses the promise to simplify: from `x + 1 > x` with `nsw`, it can conclude that the result is true.

A pass that runs an instruction earlier than the program did, or in a case where the program didn't, has to remove these flags. The promise held only where the instruction was.

## What a program can observe

The new code has to do the same as the old one in these respects:

- The calls, in order, with the same arguments, and the memory that they can read
- Volatile and atomic accesses
- The returned value, and the exposed memory when the function returns
- A `trap`, and whether the function ends at all

Everything else is free: how many instructions there are, their order, and what happens in slots that nobody else can see. If the old code did something undefined for some input, the new code can do anything for that input.

## What instructions depend on

What a pass may do with an instruction depends on its effects:

| Kind | Examples | May be removed if unused | May run where it didn't before |
|---|---|---|---|
| Only computes | `add`, `icmp`, `fmul`, `ptradd` | Yes | Yes, without its flags |
| Can be undefined | `sdiv`, `f2s` | Yes | No |
| Reads memory | `load` | Yes, unless volatile | No |
| Writes memory | `store`, `memcpy` | Only if nobody reads what it wrote | No |
| Atomic | `aload`, `axadd` | No | No |
| Calls | `call`, `asm` | Only if marked `pure` or `const` | No |

Two equal instructions that only compute can become one, if the first dominates the second. A load can be replaced by an earlier value from the same address if nothing in between can write there. Whether something can is decided by the rules in [Memory and pointers](memory.md#which-pointer-may-access-what).
