# What the standards leave open

The C and C++ standards let each compiler choose some of the rules, such as the size of a `long`. This page says what `v++` chose. It makes the same choices as clang, apart from one on Windows that's listed at the end.

Code that depends on these choices may behave differently with another compiler or on another system.

## The same everywhere

| Question | Answer |
| --- | --- |
| Bits in a byte | 8 |
| Order of bytes in memory | the lowest first |
| Negative integers | two's complement |
| `-8 >> 1` | -4: a shift to the right keeps the sign |
| A value that doesn't fit in a signed type | the high bits are dropped, so `(signed char)200` is -56 |
| `(int)1.9` | 1 |
| A number that `float` can't hold | rounded to the nearest one |
| Precision of `float` and `double` in calculations | that of the type itself |
| Several letters in quotes, `'ab'` | 24930, which is `'a' * 256 + 'b'` |
| Characters in the source file | UTF-8 |
| Size of `bool` | 1 byte |
| Size of an enumeration | 4 bytes, or 8 if a value needs it |

Overflow in signed arithmetic isn't on this list. It's an error in the program, and the optimizer relies on it not happening. [`-fwrapv`](options/wrapv.md) gives it a meaning.

## Types that differ

[Platforms](platforms.md) has the sizes of `long`, `long double`, `wchar_t`, and pointers. These are the other differences:

| System | `wchar_t` | `long double` | `ptrdiff_t` |
| --- | --- | --- | --- |
| Linux, x86-64 | signed | 80 bits | 8 bytes |
| Linux, arm64 | unsigned | 128 bits | 8 bytes |
| macOS | signed | the same as `double` | 8 bytes |
| Windows | unsigned | the same as `double` | 8 bytes |
| Windows with MinGW | unsigned | 80 bits | 8 bytes |
| WebAssembly, 32-bit | signed | 128 bits | 4 bytes |
| WebAssembly, 64-bit | signed | 128 bits | 8 bytes |

Plain `char` is unsigned on arm64 Linux, and signed everywhere else. This is the difference that most often breaks a program when it moves to arm64:

```c
char c = getchar();
while (c != EOF)   /* never ends where char is unsigned */
    c = getchar();
```

Use `int` for the result of `getchar`, or compile with [`-fsigned-char`](options/signed-char.md).

## Structures

A member starts at a multiple of its alignment, which is its size for the basic types:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/structure-layout.svg"
</figure>

Bit-fields are packed in two ways:

| Structure | Linux, macOS, WebAssembly | Windows, MinGW |
| --- | --- | --- |
| `struct { char a : 4; int b : 4; }` | 4 bytes | 8 bytes |
| `struct { char c; int b : 20; }` | 4 bytes | 8 bytes |

On Windows, a bit-field shares its storage only with neighbors whose type has the same size. Elsewhere, it uses any bits that are free.

The first bit-field gets the lowest bits, everywhere.

## Order of evaluation

C++ doesn't say in which order the arguments of a call are computed. `v++` goes from left to right in `f(a(), b(), c())`. GCC often goes from right to left, so don't depend on it.

## C++

| Question | Answer |
| --- | --- |
| `typeid(int).name()` on Linux | `i`, the [mangled name](abi.md#names) |
| Alignment that `new` guarantees | 16 bytes, or 8 on WebAssembly |
| `new int[0]` | a pointer that isn't null |
| Size of a pointer to a data member | the size of `ptrdiff_t`, or 4 bytes on Windows |
| Size of a pointer to a member function | two pointers, or 8 bytes on Windows |

On Windows, a pointer to a member function is larger when the class has several base classes.

## Limits

On Windows, clang and Microsoft's compiler always give an enumeration without a type of its own the size of `int`. `v++` makes it 8 bytes when a value doesn't fit in 4. Write the type, as in `enum big : long long`, to get the same with each compiler.
