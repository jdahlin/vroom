# Protection against Spectre: `-mfunction-return` and `-mretpoline-external-thunk`

Some processors can be tricked into guessing the wrong target of a jump and leaking data on the way. The Linux kernel works around that by sending returns and indirect calls through small functions of its own. These options make `v++` do so.

| Option | Effect |
| --- | --- |
| `-mfunction-return=thunk-extern` | a function ends in `jmp __x86_return_thunk` |
| `-mretpoline-external-thunk` | calls through a pointer go to `__x86_indirect_thunk_rax` and similar |
| `-mindirect-branch-cs-prefix` | pads those calls, so that the kernel can patch them |

You have to supply the functions yourself. For ordinary programs, leave these out; the operating system takes care of the parts that matter to them.
