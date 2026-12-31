# Built-in functions

These functions are part of the compiler, so they need no header or library. Most have names that start with `__builtin_`, and GCC and clang have them too.

```c
#include <stdio.h>

int main(void)
{
    int sum;
    if (__builtin_add_overflow(2147483647, 1, &sum))
        puts("too large");
}
```

```console
$ vcc add.c -o add
$ ./add
too large
```

The tables show what happened when a program called each one on x86-64 Linux. Most names have variants: `l` for `long`, `ll` for `long long`, and `f` for `float`.

## Hints and checks

| Function | What it does | C | C++ |
| --- | --- | --- | --- |
| `__builtin_expect`, `__builtin_expect_with_probability` | say which value is likely | yes | yes |
| `__builtin_unreachable`, `__builtin_assume` | promise something | yes | yes |
| `__builtin_unpredictable`, `__builtin_prefetch` | help the processor | yes | yes |
| `__builtin_assume_aligned` | promise where a pointer points | yes | yes |
| `__builtin_trap`, `__builtin_debugtrap` | stop the program | yes | yes |
| `__builtin_verbose_trap` | the same, with a reason | no | yes |
| `__builtin_constant_p`, `__builtin_is_constant_evaluated` | ask if it's a constant | yes | yes |
| `__builtin_choose_expr`, `__builtin_types_compatible_p` | choose by type | yes | not in C++ |
| `__builtin_classify_type`, `__builtin_offsetof` | ask about a type | yes | yes |
| `__builtin_object_size`, `__builtin_dynamic_object_size` | how much memory a pointer has | yes | yes |
| `__builtin_LINE`, `__builtin_FILE`, `__builtin_FUNCTION`, `__builtin_COLUMN` | where the caller is | no | yes |
| `__builtin_dump_struct` | print a structure | no | yes |

`__builtin_dynamic_object_size` answers only when the size is known during compilation. For `malloc(n)`, it says that it doesn't know. In C++, `__builtin_object_size` doesn't know the size of `malloc(9)` either.

## Bits and integers

| Function | What it does | C | C++ |
| --- | --- | --- | --- |
| `__builtin_clz`, `__builtin_ctz`, `__builtin_ffs`, `__builtin_popcount`, `__builtin_parity`, `__builtin_clrsb` | count and find bits | yes | yes |
| `__builtin_clzg`, `__builtin_ctzg`, `__builtin_popcountg` | the same, for any type | yes | yes |
| `__builtin_stdc_bit_width`, `__builtin_stdc_bit_ceil`, and others | the functions of C23's `<stdbit.h>` | no | yes |
| `__builtin_bswap16`, `32`, `64` | turn the bytes around | yes | yes |
| `__builtin_bswap128` | the same, for 16 bytes | no | no |
| `__builtin_bitreverse32`, `__builtin_rotateleft32`, and others | turn or rotate the bits | yes | yes |
| `__builtin_add_overflow`, `sub`, `mul` | compute, and say if it's too large | yes | yes |
| `__builtin_add_overflow_p` | GCC's way to only ask | no | no |
| `__builtin_addc`, `__builtin_subc` | add with a carry | yes | yes |

## Floating point

| Function | C | C++ |
| --- | --- | --- |
| `__builtin_inf`, `__builtin_nan`, `__builtin_huge_val` | yes | yes |
| `__builtin_isnan`, `__builtin_isinf`, `__builtin_isfinite`, `__builtin_isnormal`, `__builtin_signbit`, `__builtin_issignaling` | yes | yes |
| `__builtin_fpclassify`, `__builtin_isfpclass`, `__builtin_isgreater`, `__builtin_isunordered` | yes | yes |
| `__builtin_fabs`, `__builtin_sqrt`, `__builtin_copysign`, `__builtin_floor`, `__builtin_fma` | yes | yes |
| `__builtin_powi`, `__builtin_complex`, `__builtin_flt_rounds` | yes | yes |
| `__builtin_canonicalize`, `__arithmetic_fence` | no | no |

## Memory

| Function | What it does | C | C++ |
| --- | --- | --- | --- |
| `__builtin_memcpy`, `__builtin_strlen`, and others | the functions of `<string.h>` | yes | yes |
| `__builtin_memcpy_inline`, `__builtin_memset_inline` | without ever calling a library | no | yes |
| `__builtin_alloca` | memory from the stack | yes | yes |
| `__builtin_alloca_with_align` | the same, aligned | no | no |
| `__builtin_alloca_uninitialized` | the same, never cleared | yes | no |
| `__builtin_bit_cast` | read the bytes as another type | yes | yes |
| `__builtin_align_up`, `__builtin_align_down`, `__builtin_is_aligned` | round an address | no | yes |
| `__builtin_clear_padding` | clear the gaps in a structure | no | yes |
| `__builtin_launder`, `__builtin_addressof`, `__builtin_operator_new` | what the C++ library needs | no | yes |
| `__builtin___clear_cache` | after writing instructions to memory | yes | yes |
| `__builtin_nontemporal_store` | write past the cache | yes | yes |

`__builtin_alloca_with_align` compiles, and then the linker says `undefined symbol: alloca_with_align`. In C++, `__builtin_alloca_uninitialized` fails the same way.

## Atomics

| Function | C | C++ |
| --- | --- | --- |
| `__atomic_load_n`, `__atomic_exchange_n`, `__atomic_compare_exchange_n`, `__atomic_fetch_add`, and others | yes | yes |
| `__sync_fetch_and_add`, `__sync_bool_compare_and_swap`, and others | yes | yes |
| `__c11_atomic_fetch_add` and others | yes | yes |
| `__scoped_atomic_fetch_add` and others | no | no |

Atomics of 16 bytes call the library `libatomic`, so add `-latomic` when you link. With clang, `-mcx16` avoids that on x86-64. Here, it doesn't yet.

## Processor and stack

| Function | What it does | C | C++ |
| --- | --- | --- | --- |
| `__builtin_cpu_supports`, `__builtin_cpu_is` | what the processor can do, x86-64 only | yes | yes |
| `__builtin_return_address`, `__builtin_frame_address` | where this function was called from | yes | yes |
| `__builtin_stack_address`, `__builtin_thread_pointer` | the stack and the thread | yes | yes |
| `__builtin_readcyclecounter` | the processor's clock | yes | yes |
| `__builtin_readsteadycounter` | a clock with a fixed speed | no | no |
| `__builtin_setjmp`, `__builtin_longjmp` | jump out of functions | yes | yes |
| `__builtin_va_arg_pack` | pass variable arguments on, GCC only | no | no |
| `__builtin_unwind_init`, `__builtin_eh_return` | for a library that handles exceptions | no | no |

The functions for [vectors](vectors.md) have a page of their own. Those that stand for one instruction, such as `__builtin_ia32_crc32qi`, belong to a header such as `<immintrin.h>`. Use the names from the header.

## Ask if a function exists

```c
#if __has_builtin(__builtin_add_overflow)
```

In C++, the answer is clang's. It's 1 for some functions that give an error here, such as `__builtin_canonicalize`.
