# Language extensions

GCC and clang accept a lot that the C and C++ standards don't have, and many programs depend on it. This section says which of those extensions `v++` has, in C and in C++.

| Page | About |
| --- | --- |
| [Attributes](extensions/attributes.md) | `__attribute__((...))` and `[[gnu::...]]` |
| [Pragmas](extensions/pragmas.md) | `#pragma GCC`, `#pragma clang`, and others |
| [Inline assembly](extensions/inline-assembly.md) | `asm` statements, labels, and registers |
| [Vectors](extensions/vectors.md) | types that hold several numbers |
| [Built-in functions](extensions/builtins.md) | `__builtin_expect` and other functions that need no header |

The extensions are on by default. [`-pedantic`](options/pedantic.md) warns about some of them.

The tables show what happened when each one was compiled for x86-64 Linux and, where possible, run. "Yes" means that it compiles and does its job.

## Expressions and statements

| Extension | Example | C | C++ |
| --- | --- | --- | --- |
| Statement in an expression | `({ int y = f(); y * 2; })` | yes | yes |
| Type of an expression | `typeof(x) y;` | yes | yes |
| Type from the value | `__auto_type x = 1.5;` | yes | yes |
| Condition without a middle part | `name ?: "none"` | yes | yes |
| Range of cases | `case 1 ... 9:` | yes | yes |
| Address of a label | `goto *table[i];` with `&&label` | yes | yes |
| Difference of two labels | `&&b - &&a` | yes | no |
| Label local to a block | `__label__ done;` | yes | yes |
| Compound literal | `(int[]){1, 2, 3}` | yes | yes |
| Cast to a union | `(union u)3` | yes | yes |
| Arithmetic on `void *` | `p + 1`, `sizeof(void)` | yes | no |
| Nested function | a function inside a function | no | no |

clang doesn't have nested functions either.

## Types

| Extension | C | C++ |
| --- | --- | --- |
| `__int128` | yes | yes |
| `_BitInt(N)` | yes | yes |
| `_Float16`, `__bf16`, `__fp16` | yes | yes |
| `__float128` | yes | yes |
| `_Float128` | no | no |
| `_Complex`, also of integers | yes | yes |
| `_Decimal32`, `_Decimal64`, `_Decimal128` | no | no |
| Fixed point, `_Accum` and `_Fract` | no | no |
| `_Atomic` | yes | yes |
| `__thread` | yes | yes |
| `_Nonnull`, `_Nullable` | yes | yes |
| Blocks, `^{ ... }` with `-fblocks` | no | no |
| Matrices, `matrix_type` with `-fenable-matrix` | no | no |

Write `__float128` where you'd write `_Float128`: both are the 128-bit type of the standard for floating point.

## Arrays and structures

| Extension | Example | C | C++ |
| --- | --- | --- | --- |
| Array whose size is computed | `int a[n];` | yes | yes, with a warning |
| The same inside a structure | `struct { int a[n]; }` | wrong | no |
| Array of size zero | `int data[0];` | yes | yes |
| Array without a size, last in a structure or union | `int data[];` | yes | yes |
| Element by index | `{[2] = 7}` | yes | yes, with a warning |
| Range of elements | `{[2 ... 5] = 7}` | yes | yes, with a warning |
| Member of a member | `{.a.x = 1}` | yes | yes |
| Old style of naming a member | `{a: 1}` | yes | yes |
| Empty structure | `struct e {};` | yes | yes |
| Structure without a name | `struct { struct { int x; }; }` | yes | yes |

Don't use a computed size inside a structure in C. The program compiles without a message, but the structure gets the size 0, so writing to the array overwrites other variables. clang gives an error for it.

## Preprocessor

| Extension | C | C++ |
| --- | --- | --- |
| `#include_next` | yes | yes |
| `#embed` | yes, with a warning before C23 | yes, with a warning |
| `#warning`, `#ident` | yes | yes |
| Named variable arguments, `#define F(args...)` | yes | yes |
| Comma that disappears, `, ##__VA_ARGS__` | yes | yes |
| `__COUNTER__`, `__INCLUDE_LEVEL__`, `__BASE_FILE__`, `__FILE_NAME__`, `__TIMESTAMP__` | yes | yes |

## C++ only

Libraries use these to answer questions about types. All of them work:

* `__is_same`, `__is_trivially_copyable`, `__underlying_type`, and `__remove_cv`, which are what `<type_traits>` is made of
* `__make_integer_seq`
* `__null`
* `T...[0]`, an element of a parameter pack, before C++26

## Ask in the program

`v++` answers clang's questions about features, so one source file can handle several compilers:

```c
#if __has_attribute(cold)
#define RARE __attribute__((cold))
#else
#define RARE
#endif
```

`__has_builtin`, `__has_feature`, `__has_extension`, `__has_cpp_attribute`, and `__has_include` work the same way.

Yes isn't always the whole truth. Most of the answers are clang's, and a few of the things they promise don't exist here. `__has_attribute(target_clones)` is 1, but `v++` has only an error for that attribute in C++. The tables on these pages say what works.

## Microsoft's extensions

`__declspec` works when you compile for Windows with Microsoft's libraries. For other systems, `-fms-extensions` turns it on in C++, but not in C.

`__try` and `__except`, and assembly in Microsoft's style, `__asm mov eax, 1`, give errors. [Windows](platforms/windows.md) says what else is missing there.

## vroom's own

| Extension | Example | C | C++ |
| --- | --- | --- | --- |
| `requires` in every edition | `~Box() __requires(__is_trivially_destructible(T)) = default;` | no | yes |

`__requires` means what `requires` means in C++20, and you can use it in C++17 too. No other compiler has it.
