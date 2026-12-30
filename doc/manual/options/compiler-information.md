# Ask about the compiler: `--version` and `-print-...`

These options answer a question and exit. Scripts and build systems use them to find out what they're working with.

```console
$ v++ --version
vcc clang version 23.1.6 (vcc 1.0)
Target: x86_64-unknown-linux-gnu
Thread model: posix
```

The version line mentions clang because many build systems look for that word to decide which options a compiler takes. The number is the clang version that `v++` behaves like.

| Option | Prints |
| --- | --- |
| `--help` | the options |
| `--help-hidden` | the options, with those for vroom's developers |
| `-dumpversion` | the version number alone |
| `-dumpmachine` | the system it compiles for |
| `-print-targets` | the processors it can compile for |
| `-print-file-name=FILE` | the full path of a library, such as `libc.so` |
| `-print-prog-name=NAME` | the path of a tool, such as `ld` |
| `-print-search-dirs` | where it looks for libraries |
| `-print-libgcc-file-name` | the path of `libgcc.a` |
| `-print-resource-dir` | the directory with vroom's own headers |
