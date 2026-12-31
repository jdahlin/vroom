# Single optimizations: `-fno-shrink-wrap` and others

These turn off one step of the optimizer. They're all on from `-O1`, except `-fsorted-tables`, which starts at `-O2`. You need them when you hunt for a bug in `v++`: if a program goes wrong at `-O2` and the problem goes away with one of these, say so in your [report](../problems.md).

| Option | What it turns off |
| --- | --- |
| `-fno-rotate-loops` | moving a loop's test to its end |
| `-fno-shrink-wrap` | saving registers only on the paths that need it |
| `-fno-hoist-loop-constants` | making a loop's constants once, before the loop |
| `-fno-hoist-loop-values` | computing what doesn't change in a loop once |
| `-fno-hoist-loop-addresses` | the same for addresses |
| `-fno-hoist-loop-loads` | the same for reads from memory |
| `-fno-sink-increments` | moving `p++` after the last use of the old value |
| `-fno-address-clone` | giving each access its own address computation |
| `-fno-carry-flags` | using the processor's carry flag to detect overflow |
| `-fno-redundant-extensions` | removing conversions that change nothing |
| `-fno-sorted-tables` | searching a sorted table by halves |

[Optimization passes](../passes.md) shows what each step does to an example.

They only exist in `v++`, apart from the first two, which GCC or clang also know. Don't leave them in a build that other compilers have to understand.

`-fmerge-all-constants` lets equal constants share one address. `v++` accepts it, but it has no visible effect yet.
