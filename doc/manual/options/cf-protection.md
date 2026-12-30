# Checked jumps: `-fcf-protection`

`-fcf-protection=branch` marks the places where an indirect jump or call is allowed to land. On a processor that supports it, a jump to anywhere else stops the program. That makes it harder to turn a memory bug into an attack.

```sh
v++ -O2 -fcf-protection=branch server.cpp -o server
```

The marks are `endbr64` instructions, which older processors ignore, so the program still runs everywhere. The protection works only if every object and library in the program has the marks, and if the operating system turns it on.

`-fcf-protection=full` is meant to protect returns as well. `v++` does only the `branch` part, and doesn't mark the program as ready for the other. With `=return` alone, nothing happens and you get no warning.

This is for x86-64. The option for arm64, `-mbranch-protection`, isn't implemented, and `v++` warns you.
