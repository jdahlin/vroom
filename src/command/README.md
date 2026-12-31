# command: the front ends of the library

A front end is one compiler's manners: its options, its defaults, its look of a
diagnostic.  It turns a command line into a `vroom::Invocation` and records into
text, and compiles, links and looks for nothing itself.

| Header (`include/command/`) | Purpose | State |
|---|---|---|
| `command.h` | what all share: `CommandLine`, `ParsedCommand`, `parse` by dialect | written |
| `clang.h` | `clang`, `clang++`, `gcc`, `g++` | parser written; messages are printed in clang's look, the other formats (JSON, SARIF, HTML, applied fixes) are not |
| `rustc.h` | `rustc`, as cargo and build scripts call it | parser, `--print`, messages as text and as JSON |
| `crate-record.h` | the `.rlib` and `.rmeta` that `rustc.h` writes and reads | written |
| `messages.h` | records as clang and rustc print them | written |
| `response-file.h` | `@FILE`, between a program's arguments and a parser | GNU's quoting written, cl's is a stub |
| `gnu-linker.h` | `ld` | parser written |
| `msvc.h` | `cl` | stub |
| `presentation.h` | how a command wants its diagnostics shown | written |

A front end includes nothing of another, with one exception that is the point of it:
clang's and rustc's have a reader of GNU ld's inside (below).  `vbuild` is not one: it reads a build's
graph and parses the commands in it with these.

## Reading a command line

| File | What |
|---|---|
| `option-table.h` | the forms of an option and the table made of rows at compile time; knows no option |
| `clang-options.h` | clang's options, one row each |
| `clang-features.h` | the `-f` options, by bare name; a `-f` word is looked for only here |
| `clang-machine.h` | the `-m` options, the same way; and x86-64's features |
| `clang-developer.h` | vroom's own, for its developers: `--help-hidden` shows them |
| `clang-unimplemented.h` | options that are taken with a warning, and what does not happen |
| `rust-options.h` | those of `v++` for Rust |
| `rustc-options.h`, `rustc-reading.h`, `rustc.cpp` | rustc's: a table for its own, one behind `-C`, one behind `-Z` |
| `rust-values.h` | what the values of both are called |
| `rustc-crates.cpp`, `crate-record.cpp` | the crates that a program uses, from their records |
| `rustc-variables.cpp` | what `env!()` can ask for, of the environment |
| `rustc-answers.cpp`, `rustc-messages.cpp` | `--print` and make's rules; JSON |
| `help-table.h` | `--help`, made of the rows |
| `make-quote.h` | names as a makefile spells them |
| `gnu-linker-options.h`, `gnu-linker.cpp` | GNU ld's |
| `gnu-linker-reading.h` | what clang's front end passes linker words to |
| `command-reading.h`, `option-effects.h` | what every front end's state and rows share |
| `clang-reading.h` | what the rows write to |
| `clang.cpp` | the loop over the words, and what depends on several of them |
| `clang-answers.cpp` | `-print-search-dirs` and what `-v` says of the toolchain |
| `messages.cpp` | messages as clang prints them, for every front end (`command/messages.h`) |
| `response-file.cpp` | the words in an `@FILE` |
| `clang-sources.cpp` | the inputs: their languages and the names of their outputs |
| `clang-warnings.cpp` | what a command asks for in vain |
| `target-triple.h` | a triple as a `vroom::Target` |
| `text.h` | cutting text without exceptions |

An option is one row: name, form, effect, help.  The `-fno-` and two-dash spellings, `=` and
its missing value, the index
that finds the longest match and the names of a value in `--help` are made from the
rows by the compiler, and `options.id("MT")` of an option that does not exist, or two
rows with one spelling, do not compile.  A row never looks at another option; that is
`finish()` in `clang.cpp`.

A row writes to where the value is read: the invocation has each group once, and `Reading` only
gives it a short name (`settings()`).  What `Reading` keeps itself is what waits for the last
word: growing lists, each language's options, words that a message names.  No spelling has a row
in two tables of one front end; that does not compile either.

A command is an `Invocation` or a `Query`.  A query (`-print-search-dirs`) has the target and
sysroot of its command.  What a processor has not is the library's to know
(`choices_unsupported`); a front end asks and says it in its options' names.

**clang and the linker.**  clang hands every word of `-Wl,` and `-Xlinker`, and the options
it shares with ld (`-L`, `-l`, `-s`, `-shared`, `-T`, ...), to the linker's reader, in order.
So each is written once, in the linker's table; `ld -shared a.o` and `clang -shared a.o` meet
in one `LinkOptions`; and a library stands among the inputs where the command had it.  What
differs is what clang adds: startup files, libraries, a PIE.

**What is taken and does nothing.**  An option that is asked for and not implemented warns,
in `-Wunused-command-line-argument`: `-fsanitize=address`, `-fopenmp`, ...  A row without an
effect is for what is so anyway (`-pipe`, `-m64`).

## Who does what

| What | Where |
|---|---|
| arguments, environment, directory, clock, standard input, the streams, the exit status | the program (`bin/v++/`): it alone asks the process |
| `@FILE`, quoting | here, before the parser, reading through `vroom::Files` |
| what an option or a variable means; the words of an answer or a message | here, one front end each |
| whether a combination is possible, where a system's parts are, which jobs there are | `vroom/` |
| what a job does | the layer that does it (`frontend/`, `codegen/`, `as/`, `ld/`) |

A gap is closed where it belongs in this table, not where it is met: a program has no
workaround for a front end, and a front end none for the library.

Not there yet: `LIBRARY_PATH`, and linker options of PE.  An option whose
effect is missing (`-gz`, `-fsplit-stack`, `-Rpass=`; `-flto` where objects are not ELF) has a row and a warning that
says what does not happen (`clang-unimplemented.h`).  What no one can see the lack of is in `clang-unseen.h`.  An option
without a row is an error, never ignored.  Left out on purpose: `-fvcc-kernel`, and what gcc has and clang refuses.
