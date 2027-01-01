# Checked jumps: `-fcf-protection`

`-fcf-protection=branch` marks the places where an indirect jump or call is allowed to land. On a processor that supports it, a jump to anywhere else stops the program. That makes it harder to turn a memory bug into an attack.

```sh
v++ -O2 -fcf-protection=branch server.cpp -o server
```

The marks are `endbr64` instructions, which older processors ignore, so the program still runs everywhere. The protection works only if every object and library in the program has the marks, and if the operating system turns it on.

`-fcf-protection=return` protects returns. The processor keeps a second copy of each return address, a shadow stack, and stops the program when the two differ. That needs no extra instructions: `v++` only marks the object as ready for it. Assembly code that changes return addresses isn't ready.

`-fcf-protection=full` does both. The linker marks the program only when every object has the mark. Your code can ask with the macro `__CET__`, which is 1 for `branch`, 2 for `return`, and 3 for `full`.

This is for x86-64. The option for arm64, `-mbranch-protection`, isn't implemented, and `v++` warns you.
