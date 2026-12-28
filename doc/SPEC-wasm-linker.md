# The WebAssembly linker: what it does

What `vlink -m wasm32|wasm64` (also called as `wasm-ld`) has to do, for whoever writes or changes
it.  This is behaviour only.  How the linker is built, what its parts are called, in what order it
works and how it words its messages are its author's.

**Sources.**  The WebAssembly specification (binary format, validation); tool-conventions'
`Linking.md` (objects), `DynamicLinking.md` (`dylink.0`), `ProducersSection.md`; the threads,
memory64, extended-const and exception-handling proposals; Emscripten's documentation and the
command line `emcc` gives (`tools/building.py`, `link_lld`); `wasm-ld --help`; and what
`wasm-ld` 24 was seen to write for given inputs (the links of `src/test/vlink-wasm` and small
ones made for this text).  Nothing here is taken from lld's sources, and lld's sources are not to
be opened for work on this linker.

**What has to agree with `wasm-ld`.**  A module that loads and behaves alike: the same imports,
exports, memory and table limits, addresses that programs and Emscripten's scripts can see, and
the sections other tools read.  Not: the order of functions, types, globals, imports and exports,
the shortest form of a constant expression, or the bytes.  Two links of the same inputs give the
same bytes.

## 1. Files

- **Inputs**, in command-line order: relocatable objects (`linking` version 2), `ar` archives
  (symbol table or not, GNU long names, thin archives are an error that says so), shared modules
  (section 9), stub libraries (section 8).  The first bytes decide which.  Anything else is an
  error that names the file.
- `-lNAME` searches each `-L` directory in order for `libNAME.so` when shared libraries are
  allowed (`-Bdynamic`, `-dy`), then `libNAME.a`.  Not found: an error with `-lNAME`.
- **An archive member** is linked when it defines a symbol that something linked refers to and
  that nothing linked defines yet.  A weak reference takes no member.  `-u NAME`, the
  entry, and `--export=NAME` count as references; `--export-if-defined` takes a member too when
  one has the name.  `--whole-archive` ... `--no-whole-archive` takes all
  members between them.  The first archive on the command line that has the symbol gives it, and
  an archive may be named before what needs it.  `--start-lib` ... `--end-lib` makes objects behave as members.
- Every input is untrusted: a truncated or inconsistent file is an error that names it, never a
  crash, a hang or a read outside its bytes (`bad-*` in the tests, under ASan).
- The width is `-m wasm32` (the default) or `-m wasm64`; an object whose memory has the other
  width is an error naming the object and saying `wasm64`.
- `-o FILE` (default `a.out`).  On an error the exit status is 1 and no output is left.
- Response files are expanded before the linker is called.

## 2. Symbols

- `Linking.md` gives binding, visibility and flags.  Local symbols are their object's.  For the
  others: strong beats weak, whichever comes first; of two weak the first; two strong are an
  error naming the symbol and both files (not under `--allow-multiple-definition`, or `-z muldefs`: the
  first).  A kind that differs (function against data) is an error.
- A COMDAT group is kept from the first object that has its name; from the others, its
  functions, data segments and custom sections are dropped and references go to the kept ones.
- **A function named with two signatures** is a warning naming the function, both
  signatures as `(i32, i32) -> i32`, and the files.  The module must still validate: a reference
  with the definition's signature reaches the definition, one with another signature reaches a function of
  that other signature whose body is `unreachable`.  Its address, when taken, is that function's.  With an undefined function
  that is imported, each signature is an import of its own.  Which input came first does not matter.
- **Undefined symbols.**  A weak one is no error: a data symbol's address is 0; a function's
  address is 0 and a call to it traps (a call needs a function of the
  right signature: one whose body is `unreachable`; two of them with one signature may be the same function).
  A strong one, referred to from what is linked, is an error (`undefined symbol: NAME`, worded so because
  Emscripten's documentation and tests quote it), once a place or once a symbol, with the object
  that refers to it, unless:
  - it has `import_module` or `import_name` (the explicit-name flag): it is imported by these;
  - `--import-undefined` or `--allow-undefined`: functions are imported from `env` by their name; with the second, data symbols are 0 (with the first alone they stay errors);
  - `--allow-undefined-file=FILE` lists it (one name a line, `#` starts a comment);
  - `--unresolved-symbols=ignore-all`: a function's call traps, data is 0; `=import-dynamic`: section 9;
    `=report-all` is the default; `--warn-unresolved-symbols` makes it a warning and goes on as ignore-all;
  - a stub library has it (section 8).
- Undefined globals, tables and tags are imported from `env` in the same way; `__indirect_function_table`,
  `__stack_pointer`, `__memory_base`, `__table_base` and `__tls_base` are the linker's own.
- Names in messages are demangled (`--no-demangle`: not).
- `--trace-symbol=NAME`, `-y NAME`: a line for each file that refers to it, defines it or has it in an archive.

### Symbols the linker defines

Defined only when something refers to them, or `--export`, `--export-if-defined` or `--export-all` asks for them.  An
input's own definition wins.

| Name | Value |
|---|---|
| `__stack_pointer` | mutable global, starts at the top of the stack |
| `__dso_handle` | data, the start of the static data |
| `__data_end` | the end of the static data, zeros included |
| `__global_base` | the start of the static data |
| `__heap_base` | the first 16-aligned address after the static data and the stack |
| `__heap_end` | the initial memory's size in bytes |
| `__stack_low`, `__stack_high` | the stack's bounds |
| `__rodata_start`, `__rodata_end` | the bounds of output segment `.rodata`; 0, 0 without one |
| `__memory_base`, `__table_base` | 0 and 1 (the table base), when nothing is loaded at another place |
| `__wasm_first_page_end` | the page size |
| `__tls_base` | with threads a mutable global, 0 at the start and set for each thread; without, constant: the address of the thread-local data, or of the static data when there is none |
| `__tls_size`, `__tls_align` | constant globals, with `--shared-memory`: of the thread-local segment |
| `__start_NAME`, `__stop_NAME` | the bounds of the output segment NAME, when NAME is a C identifier; hidden |
| `__indirect_function_table` | the table of section 5 |
| `__wasm_call_ctors` | section 6 |
| `__wasm_init_memory`, `__wasm_init_memory_flag`, `__wasm_init_tls` | section 7 |
| `__wasm_apply_data_relocs` and others | section 9 |

Addresses are exported as immutable globals of the pointer's type.

## 3. What is kept

With `--gc-sections` (the default) a function, data segment, global, tag or table is in the module only when it is
reachable, by relocations, from: the entry; what is exported (section 4); symbols with the no-strip flag;
segments with the retain flag; `-u` names.  When anything of an
object is kept, its constructors are too, and what they reach; an object of which nothing else is
kept loses them, also when the command line names it.
`--no-gc-sections` keeps everything.  Debug and other custom sections do not keep anything alive.
`--print-gc-sections` lists what is dropped.  The segments `__start_NAME` and `__stop_NAME` name are kept
when either is referred to.

## 4. Entry, exports, imports

- The entry is `_start`, or `-e NAME`; missing: an error with the name.  `--no-entry`: none.  With `-shared`:
  none unless `-e` is given.  `-e` with a function that takes parameters is allowed.
- **Exported**: the memory as `memory`, unless it is imported (`--export-memory[=NAME]` exports it, also then);
  the entry; symbols with the exported flag, under their `export_name` when there is one; `--export=NAME`, an error naming it when it is not
  defined; `--export-if-defined=NAME`; `--export-dynamic`: every defined symbol of default visibility;
  `--export-all`: every defined symbol that is not local, hidden ones too, with those of the table above that make sense;
  `--export-table`: `__indirect_function_table`.  A function has its signature, a data symbol is a global with its address,
  a tag is a tag.
- **Command modules.**  In an executable whose constructors no code calls (no input refers to
  `__wasm_call_ctors` and it is not exported), each exported function runs them first: what is exported is a function that calls `__wasm_call_ctors`,
  then the real one with its parameters, then `__wasm_call_dtors` when the inputs define it, and returns the
  result.  Not when there is nothing to construct and no `__wasm_call_dtors`.
  (`Linking.md` does not say this; WASI calls such a module a command.)  Not with `-shared` or `-pie`.
- `--import-memory` imports it as `env.memory`, `--import-memory=MODULE,NAME` as that; `--import-table` the table
  as `env.__indirect_function_table`.  `--import-table` with `--export-table` is an error.

## 5. Memory and table

- **Data segments** of the inputs are joined by name into output segments: `.text.*` , `.data.*`, `.rodata.*`, `.bss.*`,
  `.tdata.*`, `.tbss.*` lose what follows (`.tbss` and `.tdata` are both `.tdata`), any other name is its own.  `--no-merge-data-segments`: each
  keeps its whole name.  Output segments lie in this order: `.tdata`, `.rodata`, `.data`, other names in
  the order they come first in the inputs, and `.bss` last.  In one, inputs lie in
  link order, each at its alignment; the segment has the largest alignment among them.  With `-pie` and `-shared` all
  but the thread-local are one segment, `.data`, at `__memory_base`.
- Zeros (`.bss`) take no bytes in the module, unless the memory is imported and nothing (section 7)
  can clear it.
- **Strings.**  At `-O1` (the default) and above, segments with the strings flag are shared: equal zero-terminated
  strings are one, and one that ends another is in it.  `-O0`: not.  A string no
  live reference reaches may be left out.  The addend of a reference stays inside its string.
- **Addresses.**  `--stack-first` (the default): the stack from 0 up to its size, then static data, from
  `--global-base` when given (less than the stack's size: an error).  `--no-stack-first`: data from `--global-base`, 1024 by default, then the
  stack, 16-aligned.  The stack is `-z stack-size=N`, 65536 by default; it is 16-aligned, or an error.
  A null pointer stays no valid object's address.
- **Limits**, in pages of 65536 bytes (`--page-size=1` or `65536`).  Minimum: `--initial-memory` when given (too
  small: an error with the bytes needed; not whole pages: an error), or what is used plus `--initial-heap` (whole pages), rounded up.
  Maximum: `--max-memory` (whole pages; not under the minimum); `--no-growable-memory`: the minimum;
  with `--shared-memory` one is required by WebAssembly: the minimum when not said.  wasm32 ends at 4 GiB, wasm64 at 16 GiB.
- **The table** has every function whose address is taken (relocations of the table-index kinds, and section 9), once each, from index
  `--table-base` (1 by default) on: 0 is the null pointer.  Two names of one function have one index.  Minimum =
  maximum = the end; `--growable-table`: no maximum.  Imported: the same limits.  It is in the module when something refers to it, or it is asked for.
  Multiple tables: those of the inputs (`tables` by symbol) come beside it.
- Overflow of a 32-bit address or of a relocated field is an error.

## 6. Constructors

`__wasm_call_ctors`, no parameters or results, calls the init functions of the linked objects by ascending priority, then in link
order; a result is dropped.  It is there when it is referred to, exported or needed for section 4.  The linker does
not call it from the start function.

## 7. Threads

- `--shared-memory` needs every object to allow the `atomics` and `bulk-memory` features (section 10), else an error with the
  feature's name; the memory is shared.  Without it thread-local data is ordinary data (one
  thread) and `R_WASM_MEMORY_ADDR_TLS_SLEB` is relative to `__tls_base`.
- Several instances share one memory, so data must be written once: every segment is passive, and the start function
  `__wasm_init_memory` writes them.  It uses a 32-bit word of the static data after everything else (`__wasm_init_memory_flag`), 0 at first: the instance that changes it from 0
  to 1 copies the data (`memory.init`), clears `.bss` (`memory.fill`), stores 2 and wakes the rest
  (`memory.atomic.notify`); one that finds 1 waits (`memory.atomic.wait32`) until it is no longer 1; one that finds 2 goes on.
  Then each drops the segments (`data.drop`) except the thread-local one, which later threads need.
- Thread-local data is one output segment, `.tdata`.  `__wasm_init_tls(block)` sets `__tls_base` to `block` and copies
  the segment there; Emscripten's thread start calls it with a block of `__tls_size` bytes at `__tls_align`.  The first
  thread's block is the segment's own place, which `__wasm_init_memory` fills and sets `__tls_base` to.
- With an imported memory that is not shared nothing says it is zero: `.bss` has to be cleared, or be
  bytes in the module.
- `--no-check-features` leaves the check of features out.

## 8. Stub libraries

A text file whose first line is `#STUB`, how `emcc` tells which functions JavaScript gives.  Then lines `NAME` or `NAME: DEP, DEP`;
`#` starts a comment.  An undefined symbol NAME is imported from `env`; where NAME is used, each DEP has to be defined and is exported (an archive
member that defines it is taken); not defined: an error with DEP, NAME and the file.  A name that is not used has no effect.

## 9. Loadable modules (`DynamicLinking.md`)

- **`-shared`**: `dylink.0` is the first section, with the memory's and table's sizes and alignments (log2), the modules needed (section below), the
  thread-local exports, the weak imports, and `-rpath` paths.  The memory, `__indirect_function_table`, `__memory_base` and
  `__table_base` are imported from `env`, and `__stack_pointer` and `__tls_base` when used.  Data lies at `__memory_base`, table entries at `__table_base`.  No entry;
  every defined symbol of default visibility is exported, unless `--no-export-dynamic`; an exported data
  symbol's value is its offset from `__memory_base`.  `__wasm_call_ctors` is exported, for the loader to call.
- **References.**  A GOT relocation is to a global with the symbol's address.  When the symbol can come from another module, or be
  replaced by one (exported from a `-shared` module, without `-Bsymbolic`), it is an import, mutable: `GOT.mem.NAME` for data, `GOT.func.NAME`
  for a function's table index.  Otherwise it is the module's own global: constant where the address is known, else set at the start.  A
  function that another module may replace is called through an import `env.NAME`, and exported too.
- Undefined symbols follow section 2; `--unresolved-symbols=import-dynamic` leaves them to the loader: a called function is an import of `env`, an address one of the GOT.
- **Addresses in data** (`R_WASM_MEMORY_ADDR_I32`, `TABLE_INDEX_I32` and the 64-bit ones) are written at run time by `__wasm_apply_data_relocs`, which is exported and which the loader calls before the constructors; those in thread-local data by a function that
  `__wasm_init_tls` runs for each thread.  Globals that need an addition are set before any code runs: by constant
  expressions with `extended-const` (when that feature is allowed), otherwise by the start function.
- An absolute relocation (`..._LEB`, `..._SLEB`) of a symbol in a `-shared` or `-pie` link is an error with the object, the relocation, the symbol and the advice `-fPIC`; so is a relative one of
  a symbol that is undefined.
- **`-pie`**: as `-shared` for the bases, but with the entry and what an executable exports; its own symbols
  are not replaced.  `-pie` with `-shared` is an error; each is with `--export-table`, `--global-base` and `--table-base`.
- **A main module**: an executable linked with `--unresolved-symbols=import-dynamic` or with `-Bdynamic`, which has fixed
  addresses but takes symbols from loaded ones; `dylink.0` has memory size 0 and the number of its own table entries.
- **Shared modules as inputs**: under `-Bdynamic` or `-shared`, their exports define symbols: functions by their signature, exported globals as data,
  except the names that start with `__wasm_`; they are listed as needed by the file's base name; nothing of their code is
  copied.  Their thread-local exports are thread-local.  A signature that differs from a use is an error naming both, unless `--no-shlib-sigcheck`.  Under `-Bstatic` such an input is an
  error.
- wasm64: the pointer globals and constants are `i64`, the table's index type and `GOT.func` too.

## 10. Custom sections

- `name`: the module's name (the output's base name, or `-soname`), functions with demangled names, globals, data segments.  Left out by
  `--strip-all` (`-s`); `--strip-debug` (`-S`) keeps it.
- `producers`: the union of the inputs', each field's entries once.  Left out by `--strip-all`.
- `target_features`: the features used by the inputs (`+`), sorted, with `--extra-features`; `--features=LIST` is the whole
  list, and an object that uses another is an error with the feature and the object.  An object that refuses (`-`) a feature
  that another uses is an error.  Left out by `--strip-all`.
- `.debug_*`: joined by name in link order, with `R_WASM_FUNCTION_OFFSET` relative to the code section's contents and
  `R_WASM_SECTION_OFFSET` to the joined section.  What refers to a dropped function gets a value no function
  has: -2 in `.debug_ranges` and `.debug_loc`, where -1 selects a base address and 0, 0 ends a list, and -1 elsewhere, as DWARF's consumers expect of a linker.  `--strip-debug` leaves them out.
- Others are joined by name.  `--keep-section=NAME` keeps one that a strip option would leave out.  `linking` and `reloc.*` are not in the output.

## 11. Options

Long options have one dash or two and take `=VALUE` or the next argument, as `wasm-ld --help` lists them.  An option that is
not known is an error with the option.
- Accepted and without effect: `--color-diagnostics`, `--threads`, `--lto-*`, `--thinlto-*`, `--mllvm`, `--save-temps`, `--experimental-pic`, `--error-limit` (it
  may limit), `--rsp-quoting`, `--compress-relocations`, `-O` above 2.
- `--build-id` takes no separate argument; the section is not written yet (`TODO.md`).
- An error that says the option is not supported: `--wrap`, `--relocatable` (`-r`), `--emit-relocs`, `--reproduce`, `--cooperative-threading`.
- `--fatal-warnings`: a warning is an error.  An unknown `-z` value: a warning.
- `--version`, `-v`: a line that begins with `LLD ` and a version, which `emcc` and CMake read.
- `-t`: the files linked.  `-Map=FILE`: a map; `-` is the standard output.  `--why-extract=FILE`: why each member was taken.

## 12. Limits and speed

Everything of a link hangs off that link: `vbuild` and the tests run links in one process, at the same time.  Work grows with the
inputs, not with their square: Skia's test program is 27 MB from 1,900 objects.
Input is mapped, not copied; relocations are applied to the output.

## 13. How it is tested

`vtest vlink-wasm` (`src/test/vlink-wasm`, what a loader sees of each module, and corrupt inputs), `vtest --tests --preset wasm` (C and C++ programs, exceptions, threads and
Emscripten's own library, linked and run by node), and the packages.
