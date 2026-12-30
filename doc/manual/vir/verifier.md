# Rules for a valid function

The verifier checks that a function follows the rules of VIR. If you change a pass or write VIR by hand, it tells you what's wrong and where:

```text
@f b2.3: T2: add: operand b has type i32
```

This is instruction 3 of block `b2` in `@f`, counted from 0, and it breaks rule `T2`. Use the rule to look it up here.

`virtest` checks each file. In the compiler, [`-fvir-verify`](tools.md#check-the-vir) checks each function when it's built, and `-fvir-passes=verify` after each pass.

## Structure

| Rule | Says |
|---|---|
| `S1` | The version is 1, and constants come before blocks |
| `S2` | Constants are well formed and there are no duplicates. A slot or block whose address is taken exists |
| `S3` | A block isn't empty and has one terminator, at the end |
| `S4` | Block parameters are at the start of the block |
| `S5` | `param` is only in the entry block, and names an argument that the signature has, with its type |

## Types

| Rule | Says |
|---|---|
| `T1` | The instruction exists, and can give this type |
| `T2` | Each operand exists and has the right type |
| `T3` | The instruction has only flags that it can have. Conditions are valid |
| `T4` | The width of a `load`, `store`, or `ext` fits the type |
| `T5` | The size of a `memcpy` or `memset` is a constant |
| `T6` | `proj` takes a result that exists, with its type. `carry` is right after its addition or subtraction, and the `proj`s of a `umulwide` right after it |

## Control flow

| Rule | Says |
|---|---|
| `C1` | Each block can be reached. The entry has no parameters, and nothing jumps to it |
| `C2` | A block comes after the block that dominates it |
| `C3` | A `br` passes arguments of the right types |
| `C4` | The targets of other terminators have no parameters |
| `C5` | The cases of a `switch` are sorted and don't overlap |
| `C6` | Each `ibr` lists each block marked `addr`, and no others |
| `C7` | The targets of an `asmgoto` can't be reached from anywhere else |
| `C8` | There's no `suspend` after coroutines have been split |
| `D1` | A value is defined on every way to its use |

## Calls and assembly

| Rule | Says |
|---|---|
| `A1` | The arguments and the result of a call match the signature |
| `A2` | The values of a `ret` match the function's signature |
| `A3` | Only a `trap` follows a call marked `noreturn` |
| `A4` | The operands of an `asm` match its template |
| `A5` | A `pure` or `const` call doesn't return its result in memory |

## Exceptions

| Rule | Says |
|---|---|
| `E1` | Exception instructions appear only in a function with a `personality` |
| `E2` | An `invoke` unwinds to a landing pad. Its other target has no other way in |
| `E3` | A landing pad is reached only by exceptions, and starts with its `landingpad` |
| `E4` | `ehtypeid` names a type that some landing pad catches |

## Memory, function flags, and the rest

| Rule | Says |
|---|---|
| `M1` | A slot's alignment is a power of 2, and its size fits. With `exposure`, the `exposed` flags are right |
| `M2` | A volatile access or a vector access has no alias tag |
| `M3` | `zeros` and `bits` are only on loads that can have them |
| `F1` | There's no floating point in a function marked `nofp` |
| `F2` | `va_start` is only in a function with variable arguments |
| `G1` | Debug values are in order, in front of an instruction |
| `G2` | A debug value is defined where it's used |
| `N1` | The function is in [canonical form](control-flow.md#the-order-of-blocks) |

## Limits

A function that's too large for one of these is an error:

| What | At most |
|---|---|
| Instructions in a function | 16,777,216 |
| Blocks | 2,097,152 |
| Parameters of a block | 65,535 |
| Slots | 4,194,304, each smaller than 1 TiB |
| Constants | 8,388,608 |
| Cases of a `switch` | 1,048,576 |
| Arguments in a signature | 65,535, each with at most 8 parts |
| An argument passed in memory | 256 MiB |
