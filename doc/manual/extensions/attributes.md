# Attributes

An attribute tells the compiler something about a function, variable, or type that the language has no word for. This page lists which attributes `v++` follows.

```c
#include <stdio.h>

struct __attribute__((packed)) header { char kind; int length; };

int main(void) { printf("%zu\n", sizeof(struct header)); }
```

```console
$ vcc header.c -o header
$ ./header
5
```

Without the attribute, the size is 8. You can also write it as `[[gnu::packed]]`.

The tables show what happened on x86-64 Linux:

* Yes: it works.
* Ignored: it's accepted without a message, and changes nothing.
* Error: the file doesn't compile.

An ignored attribute is harmless when it only helps the compiler make better code. Some aren't, and there's a list of those at the end.

## Functions

| Attribute | What it asks for | C | C++ |
| --- | --- | --- | --- |
| `always_inline`, `gnu_inline` | copy the function into its callers | yes | yes |
| `noinline` | never copy it into a caller | yes | yes |
| `flatten` | inline every call in this function | yes | yes |
| `const` | the result depends on the arguments only | yes | yes |
| `pure` | the function changes nothing | ignored | ignored |
| `malloc`, `alloc_size`, `assume_aligned`, `returns_nonnull` | more about the result | ignored | ignored |
| `hot`, `cold` | how often it runs | ignored | ignored |
| `optnone` | don't optimize | ignored | ignored |
| `disable_tail_calls`, `not_tail_called` | keep the call in stack traces | yes | yes |
| `musttail`, on a `return` | reuse the caller's stack frame | yes | yes |
| `naked` | no code but the assembly in it | yes | yes |
| `constructor`, `destructor`, also with a priority | run before or after `main` | yes | yes |
| `noreturn`, `nothrow`, `returns_twice` | how it returns | yes | yes |
| `overloadable` | several functions with one name | yes | not needed |
| `enable_if` | choose the function by the value of an argument | error | yes |
| `pass_object_size` | pass the size of the array too | yes | yes |

## Calling and processors

| Attribute | What it asks for | C | C++ |
| --- | --- | --- | --- |
| `target` | instructions for this function only | yes | yes |
| `target_clones` | one version for each processor | ignored | error |
| `ms_abi` | the calling convention of Windows | yes | error |
| `preserve_most` | the caller keeps its registers | yes | yes |
| `preserve_none` | the opposite, with more arguments in registers; x86-64 and arm64, not on Windows | yes | yes |
| `interrupt` | a handler for the processor | yes | error |
| `zero_call_used_regs` | clear registers at the end | ignored | error |
| `patchable_function_entry` | room for a patch at the start | ignored | error |
| `nocf_check` | no landing pad for `-fcf-protection` | ignored | error |

## Symbols

| Attribute | What it asks for | C | C++ |
| --- | --- | --- | --- |
| `visibility` | whether other libraries see it | yes | yes |
| `weak`, `alias` | another definition may replace it; a second name | yes | yes |
| `weakref` | a name that may be missing | ignored | error |
| `ifunc` | choose the function when the program starts | yes | yes |
| `section` | where it goes | yes | yes |
| `used` | keep it, also if nothing uses it | yes | yes |
| `retain` | the linker keeps it too | ignored | ignored |
| `tls_model` | how to reach a thread's variable | yes | yes |

## Variables and types

| Attribute | What it asks for | C | C++ |
| --- | --- | --- | --- |
| `aligned`, `packed` | where in memory | yes | yes |
| `ms_struct`, `gcc_struct` | bit-fields as on Windows, or as on Linux | yes | yes |
| `transparent_union` | an argument of several types | yes | error |
| `may_alias` | may point to any type | yes | yes |
| `vector_size`, `ext_vector_type` | a [vector](vectors.md) | yes | yes |
| `mode` | a type of a given size | yes | yes |
| `cleanup` | call a function at the end of the block | yes | yes |
| `uninitialized` | no `-ftrivial-auto-var-init` here | ignored | yes |
| `nonstring` | text without a zero at the end | yes | error, if the zero doesn't fit |
| `counted_by` | which member has the array's length | ignored | error |

## Warnings and checks

| Attribute | What it asks for | C | C++ |
| --- | --- | --- | --- |
| `deprecated`, `unavailable` | a warning or an error for each use | yes | yes |
| `error` | an error if a call remains | yes | yes |
| `warning` | [a warning](../warnings/attribute-warning.md) if a call remains | yes | yes |
| `diagnose_if` | a message of your own | ignored | yes |
| `warn_unused_result`, `nonnull` | warnings for the callers | yes | yes |
| `format` | check the arguments as for `printf` | yes | yes |
| `format_arg` | returns a format like the one it gets | yes | ignored |
| `sentinel` | the last argument has to be null | ignored | ignored |
| `unused`, `fallthrough` | no warning here | yes | yes |
| `no_stack_protector` | no [`-fstack-protector`](../options/stack-protector.md) | ignored | yes |
| `no_instrument_function` | no calls from `-finstrument-functions` | yes | yes |
| `no_sanitize` | no run-time checks, which `v++` doesn't have yet | ignored | ignored |

`format` checks `printf` formats, as [`-Wformat`](../warnings/format.md) says. For `scanf`, `strftime` and the other kinds it checks nothing.

## GCC only

`noclone`, `noplt`, `access`, `optimize`, `simd`, `copy`, and `scalar_storage_order` belong to GCC. clang doesn't have them. In C, `v++` warns about them:

```console
$ vcc -c sum.c
sum.c:6:16: warning: unknown attribute 'noclone' ignored; did you mean 'noinline'? [-Wunknown-attributes]
```

In C++, it ignores them without a message. `scalar_storage_order` is the one to look for: the bytes stay in the processor's order.

## Attributes to watch for

A program that depends on one of these can behave differently, and `v++` doesn't tell you:

* `weakref` in C: the program doesn't link if the name is missing.
* `target_clones` in C: you get the ordinary version only.
* `zero_call_used_regs` and `nocf_check` in C: the registers and the landing pad stay.
* `retain`: the linker can remove the variable when you use `--gc-sections`.
* `no_stack_protector` in C: the check stays, which breaks a function that runs before the check works.
* `optnone`: the function is optimized like the others. To debug it, compile the file with `-O0`.
