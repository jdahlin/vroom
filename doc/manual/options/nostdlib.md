# Without the system's libraries: `-nostdlib`

`-nostdlib` links only what you name. The C and C++ libraries are left out, and so is the startup code that calls `main`.

This program has no library at all, so it has to talk to Linux directly:

```cpp
extern "C" void _start() {
  asm volatile("mov $60, %%eax\n xor %%edi, %%edi\n syscall"
               : : : "eax", "edi");
}
```

```sh
v++ -nostdlib -static start.cpp -o start
```

It exits with status 0, and the file is about a kilobyte.

To leave out only a part, use one of these:

| Option | Leaves out |
| --- | --- |
| `-nostartfiles` | the startup code |
| `-nodefaultlibs` | the libraries |
| `-nostdlib++` | the C++ library |

If you get `undefined symbol: __libc_start_main`, you left out the C library and kept the startup code, which needs it.
