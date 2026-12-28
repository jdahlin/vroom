# command: the front ends of the library

A front end is one compiler's manners: its options, its defaults, its look of a
diagnostic.  It turns a command line into a `vroom::Invocation` and records into
text, and compiles, links and looks for nothing itself.

| Header (`include/command/`) | Purpose | State |
|---|---|---|
| `command.h` | what all share: `CommandLine`, `ParsedCommand`, `parse` by dialect | written |
| `clang.h` | `clang`, `clang++`, `gcc`, `g++` | parser written, options being ported; printing is a stub |
| `msvc.h` | `cl` | stub |

A front end includes nothing of another.  `vbuild` is not one: it reads a build's
graph and parses the commands in it with these.

## Reading a command line

| File | What |
|---|---|
| `option-table.h` | the forms of an option and the table made of rows at compile time; knows no option |
| `clang-options.h` | clang's options, one row each |
| `clang-features.h` | the `-f` options, by bare name; a `-f` word is looked for only here |
| `gnu-linker-options.cpp` | GNU ld's, behind `-Wl,` and `-Xlinker` |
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

Not there yet: response files, `-Wa,`, `-Wp,`, `-MQ`, `C_INCLUDE_PATH` and its like, linker
options of Mach-O and PE, and the options of `driver/cmdline.cpp` without a row.  An
option without a row is an error, never ignored.
