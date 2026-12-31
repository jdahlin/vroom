# Options for the assembler: `-Wa`

`-Wa,` passes options to the assembler. In `v++`, the assembler is a part of the compiler, and it knows three:

| Option | Effect |
| --- | --- |
| `-Wa,--noexecstack` | marks the stack as not executable |
| `-Wa,--execstack` | marks it as executable |
| `-Wa,--fatal-warnings` | makes the assembler's warnings errors |

Anything else is an error. You only need the first for your own assembly files, since compiled code is marked already.
