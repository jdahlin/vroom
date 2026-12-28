# command: the front ends of the library

A front end is one compiler's manners: its options, its defaults, its look of a
diagnostic.  It turns a command line into a `vroom::Invocation` and records into
text, and compiles, links and looks for nothing itself.

| Header (`include/command/`) | Purpose | State |
|---|---|---|
| `command.h` | what all share: `CommandLine`, `ParsedCommand`, `parse` by dialect | written |
| `clang.h` | `clang`, `clang++`, `gcc`, `g++` | parser written, options being ported; printing is a stub |
| `gnu-linker.h` | `ld` | parser written, options being ported |
| `msvc.h` | `cl` | stub |

A front end includes nothing of another, with one exception that is the point of it:
clang's has a reader of GNU ld's inside (below).  `vbuild` is not one: it reads a build's
graph and parses the commands in it with these.

## Reading a command line

| File | What |
|---|---|
| `option-table.h` | the forms of an option and the table made of rows at compile time; knows no option |
| `clang-options.h` | clang's options, one row each |
| `clang-features.h` | the `-f` options, by bare name; a `-f` word is looked for only here |
| `gnu-linker-options.h`, `gnu-linker.cpp` | GNU ld's |
| `gnu-linker-reading.h` | what clang's front end passes linker words to |
| `command-reading.h`, `option-effects.h` | what every front end's state and rows share |
| `clang-reading.h` | what the rows write to |
| `clang.cpp` | the loop over the words, inputs, and what depends on several words |
| `target-triple.h` | a triple as a `vroom::Target` |
| `text.h` | cutting text without exceptions |

An option is one row: name, form, effect, help.  The `-fno-` and two-dash spellings, `=` and
its missing value, the index
that finds the longest match and the names of a value in `--help` are made from the
rows by the compiler, and `options.id("MT")` of an option that does not exist, or two
rows with one spelling, do not compile.  A row never looks at another option; that is
`finish()` in `clang.cpp`.

**clang and the linker.**  clang hands every word of `-Wl,` and `-Xlinker`, and the options
it shares with ld (`-L`, `-l`, `-s`, `-shared`, `-T`, ...), to the linker's reader, in order.
So each is written once, in the linker's table; `ld -shared a.o` and `clang -shared a.o` meet
in one `LinkOptions`; and a library stands among the inputs where the command had it.  What
differs is what clang adds: startup files, libraries, a PIE.

Not there yet: `-z`, `--eh-frame-hdr`, `--hash-style`; response files, `-Wa,`, `-Wp,`, `-MQ`, `C_INCLUDE_PATH` and its like, linker
options of Mach-O and PE, and the options of `driver/cmdline.cpp` without a row.  An
option without a row is an error, never ignored.
