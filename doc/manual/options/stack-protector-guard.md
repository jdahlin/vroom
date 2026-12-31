# Place of the secret value: `-mstack-protector-guard`

The [stack protector](stack-protector.md) compares a secret value at the start and end of a function. On Linux, the C library keeps that value in a fixed place for each thread. A kernel has to keep it somewhere else, and these options say where.

| Option | Effect |
| --- | --- |
| `-mstack-protector-guard=tls` | relative to a register that points to the thread's data |
| `-mstack-protector-guard-reg=gs` | the register to use |
| `-mstack-protector-guard-offset=N` | how far from the register |
| `-mstack-protector-guard-symbol=NAME` | a variable instead of a number |

`global` and `sysreg` are also accepted for the first one. `sysreg` is for arm64. On x86-64 Linux, `v++` still uses the thread's data with `global`.
