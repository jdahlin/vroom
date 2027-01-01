# Options for the linker: `-Wl`

`-Wl,` passes options on to the linker, with commas instead of spaces:

```sh
v++ main.o -Wl,-rpath,/opt/lib -Wl,--gc-sections -o main
```

`-Xlinker` passes on one word at a time.

vroom has a linker of its own, and always uses it. `-fuse-ld=lld` and the like are accepted and change nothing. On Linux, it takes the options of GNU `ld`. These are the ones you're most likely to need:

| Option | Effect |
| --- | --- |
| `-Wl,-rpath,DIR` | the program looks for shared libraries in `DIR` |
| `-Wl,-soname,NAME` | sets the name that a shared library is known by |
| `-Wl,--gc-sections` | drops functions that nothing uses; see [Sections](sections.md) |
| `-Wl,--as-needed` | leaves out shared libraries that nothing uses |
| `-Wl,--whole-archive` | includes all of the static libraries that follow |
| `-Wl,--version-script=FILE` | controls which symbols a library shows |
| `-T FILE` | uses a linker script |
| `-e NAME` | starts the program at `NAME` |
| `-Wl,-Map=FILE` | writes a list of what went where; not for macOS or WebAssembly |
| `-s` | leaves out the symbol table, for a smaller file |
| `-rdynamic` | lets libraries see the program's own functions, for plugins and stack traces |
| `-r` | combines objects into one object |

End `--whole-archive` with `-Wl,--no-whole-archive`, or it also applies to the system's libraries, and you get duplicate symbols.

## Limits

An option that the linker doesn't know is an error, and `--defsym` is one of those. `-u NAME` isn't implemented. The list that `-Map` writes leaves out the assignments of a linker script.
