# Code for arm64

Without options, `v++` makes code that runs on every 64-bit Arm processor. That includes NEON, Arm's vector instructions, which `v++` uses for loops from `-O2`.

The code works, but isn't as well tuned as on x86-64. Several [optimization passes](../passes.md) don't run for arm64 yet.

## Choose a processor

`-march` and `-mcpu` decide two things: whether `v++` uses the atomic instructions that came with Armv8.1, and which [macros](#intrinsics) tell a program what the processor has. Without the atomic instructions, an atomic addition is a loop of several instructions. With them, it's one:

```sh
v++ -O2 -march=armv8.1-a counter.cpp -o counter
```

| Option | Atomic instructions |
| --- | --- |
| none, `-march=armv8-a`, `-mcpu=cortex-a53`, `-mcpu=cortex-a72` | no |
| `-march=armv8.1-a` and later, `-march=armv9-a` | yes |
| `-mcpu=neoverse-n1`, `-mcpu=apple-m1`, and other newer processors | yes |
| `-march=armv8-a+lse`, `-mcpu=neoverse-n1+nolse` | as you say, with `+lse` or `+nolse` |

On macOS, they're always on, because every Mac with an Arm processor has them.

The names are clang's. Any other name is an error, such as `unsupported argument 'neoverse-nl' to option '-mcpu='`. That includes a few that only GCC knows, such as `-mcpu=xgene1`.

`-mtune` takes the same processor names and has no effect.

## Intrinsics

`<arm_neon.h>` and `<arm_acle.h>` are vroom's own. They cover vectors up to Armv8.7, including half precision, dot products, matrix multiplication, and cryptography.

```c
#include <arm_neon.h>

float32x4_t add(float32x4_t a, float32x4_t b) { return vaddq_f32(a, b); }
```

Macros such as `__ARM_FEATURE_DOTPROD` follow `-march` and `-mcpu`, so a library that looks for them chooses its faster code. The macros for SVE and SME are never defined, not even with `+sve`.

Unlike in clang, you can call the functions for newer instructions without an option. `vdotq_s32` compiles without `+dotprod`, and it's up to you to check that the processor has it.

`__builtin_cpu_supports` is only for x86-64. On Linux, ask the system instead:

```c
#include <asm/hwcap.h>
#include <stdio.h>
#include <sys/auxv.h>

int main(void) {
  puts(getauxval(AT_HWCAP) & HWCAP_ASIMDDP ? "dot products" : "no dot products");
}
```

## SVE and SME

`v++` doesn't turn loops into SVE, the vectors whose size depends on the processor. In C++, functions can take and return SVE values (`__SVUint32_t`, `__SVBool_t` and the others), called as clang's are, and about 27 of clang's `__builtin_sve_` functions work: the ones V8 uses. C can only pass such values to inline assembly. Unlike clang, `v++` doesn't ask for `target("sve")` or `+sve` around them. `<arm_sve.h>` has [only a few functions](https://github.com/jdahlin/vroom/issues/2074), and `<arm_sme.h>` only a few that ask about the size of vectors. The assembler knows many of the instructions, so you can write them in [assembly](../assembler-linker.md).

## Options for arm64

| Option | Effect |
| --- | --- |
| [`-mstrict-align`](../options/strict-align.md) | no unaligned access |
| [`-mgeneral-regs-only`](../options/general-regs-only.md) | no vector or floating-point registers |
| [`-mstack-protector-guard=sysreg`](../options/stack-protector-guard.md) | where the stack protector's secret is |

These are accepted, but don't do what they do in clang:

| Option | What happens |
| --- | --- |
| `-mbranch-protection` | a warning, and [no protection](https://github.com/jdahlin/vroom/issues/1993) |
| `-fpatchable-function-entry` | a warning, and no space for patches |
| `-moutline-atomics` | [no effect](https://github.com/jdahlin/vroom/issues/1992) and no message |

## Read the assembly

With `-S`, `v++` writes NEON instructions as numbers, such as `.inst 0x1e2603e0`. Make an object file instead, and let a disassembler show their names:

```sh
v++ --target=aarch64-linux-gnu -O2 -c sum.cpp
aarch64-linux-gnu-objdump -d sum.o
```

## Limits

- In C, most operators on vector types work on [one element at a time](https://github.com/jdahlin/vroom/issues/2212). In C++, `+` and `*` use NEON, but comparisons don't.
- In C, NEON functions copy their arguments back and forth, which makes them slower than they should be.
- A loop that looks for the [largest element](https://github.com/jdahlin/vroom/issues/1996) of an array isn't vectorized.
- There's no support for big-endian arm64.
