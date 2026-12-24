# Rust front end

`src/frontend/rust/` compiles Rust to VIR with the shared
`codegen::gen::FunctionBuilder`, as `v++ x.rs -o x`, `-c` or `-S`.  It is a
hobby project in the spirit of gccrs, not part of any release gate.

## Decisions

- **Reuse Rust's own library.**  The goal is to compile the `core` (then
  `alloc` and `std`) sources that rustc ships, not to write another one.
  `prelude.cpp` is a stand-in so that programs could run before that; it does
  not grow, and goes file by file.
- **Library version 1.49**, the one gccrs works against: later ones use more
  unstable language (const traits, `rustc_intrinsic`, more specialization).
  `https://static.rust-lang.org/dist/rust-src-1.49.0.tar.gz`, SHA-256
  `474a0fd0c1da720eb9fa701c73ced702a7599eb265333a18c1b25feeb9566f8e`.  It is
  MIT or Apache-2.0; it is fetched, not copied into the tree.
- **Not rustc's compiled `libcore.rlib`**: generic functions are in its
  metadata as serialized MIR, in a format private to each rustc build.
- **VIR is extended only when a complete feature is blocked on it.**  Nothing
  has been so far.

## How it works

Tokens, a syntax tree, a tree of modules with the items and imports each names
(`names.cpp`), then for each function
that is used and each set of generic arguments: checked (`checker.h`, results
kept in the tree) and lowered at once (`lower.h`).  So a generic function's
body is checked only when it is instantiated, like a C++ template.

Every path keeps the module it is written in, so it means the same wherever
its function is instantiated.  A block is a module of its own whose names hide
those around it.  Core is the first crate of every unit; `std` is another name
of it.

A macro's call is matched token by token, all ways through a rule at once, as
rustc does (`parse-macros.cpp`); what it becomes is a run of tokens that the
parser reads in place of the call (`macros.cpp` writes them).  What `$e:expr`
matched stands there between two group tokens, so it stays one operand.  Each
token's `Location` names the expansion that wrote it: that is the hygiene of
variables and labels, what `$crate` means, and how a panic or an error finds
the call.  Function bodies are read after the crate's items, so that they may
call by path a macro defined further down.

- Structs are laid out in declaration order, enums as a tag and the fields; an
  enum of a reference or function pointer or nothing has no tag, so
  `Option<&T>` is a pointer in memory and in an `extern "C"` call.  Other
  niches are not used (`Result<&T, ()>` is 16 bytes, rustc's 8).  `repr(C)`
  enums have an `int` tag and a union behind it.
- A generic function that instantiates itself ends in an error after 128, a type or
  expression nested past a fixed depth in "not supported yet".
- Overflow panics at `-O0` and wraps from `-O1`, as rustc's debug and release
  builds.  Bounds and division are always checked.  A panic writes its message
  to stderr and exits with 101, without unwinding.
- Symbols are mangled by the v0 scheme, without back references or a crate
  hash.

## What works

Functions, structs, tuples, enums, arrays, slices, `str`, references, raw
pointers, function pointers, statics and constants; `match` with
exhaustiveness, `if let` chains, `let else`, `?`, labelled loops, `for` over
iterators; generics, traits with default methods and associated types,
operator traits, `derive` of `Debug`, `Clone`, `Copy`, `PartialEq`, `Eq`;
`println!` and the like with their options, `assert!`, `panic!`, `matches!`.

Modules, inline and in files (`#[path]` too); `use` with lists, globs, renames
and re-exports; items and `use` in blocks; visibility of items, fields and
methods; trait methods only where the trait is in scope; `cfg`, `cfg_attr`
and `cfg!`.  `-MD` lists the modules' files.

`macro_rules!`: all fragments, nested repetitions, macros that define macros,
hygiene, `$crate`; calls as expressions, statements, items, members of traits
and impls, types and patterns; textual scope, `#[macro_use]`,
`#[macro_export]`, and macros named by a path or a `use`.  `stringify!`,
`concat!`, `line!`, `column!`, `file!`, `compile_error!`, `debug_assert!`.
What differs from rustc:

- a call by path among items, or in a constant's value, finds only macros
  defined before it;
- a matcher whose fragment is followed by a token that Rust reserves
  (`$e:expr [`) is accepted;
- a `vis`, `item`, `meta` or `stmt` fragment given on to another macro can be
  taken apart there;
- a macro given on by `use` is visible wherever its module is;
- `stringify!` breaks no long line, and next to a macro's variable may put a
  blank where rustc puts none.

**Not checked: moves and borrows.**  A program rustc rejects for either
compiles here.  An item of an inner block does not hide a variable of the
same name outside it, as it does in Rust.

Refused with an error at the construct: `macro` items, `${count(x)}`, closures,
generic traits, `impl Trait`, `dyn Trait`, associated constants, const
generics, `<T as Trait>::`, slice patterns, 128-bit integers, `Drop`, and
everything on the heap (`String`, `Vec`, `Box`).

## Known gaps

Found by a review of the first version, not fixed yet:

- Arithmetic that overflows in a constant is E0080 only where `constant.cpp`
  can evaluate it: behind a call or an `if` it wraps from `-O1` on.
- A large literal without a suffix under a cast is typed `i32` in an array's
  length or a discriminant.
- An or-pattern inside an or-pattern gives a wrong E0408.
- No tests for deep `else if` and `&&` chains (tried by hand).
- `v++ -E x.rs` exits with 0 without doing anything.
- An `f32` literal is rounded twice, through `f64`.
- `{:?}` of a float such as 0.00001 does not switch to rustc's exponent form.
- `Eq` is taken to hold where only `PartialEq` was asked for.
- A static's whole image is allocated in the compiler, however large.
- The syntax tree has its own arena, not `common/region.h`'s.
- Diagnostics are printed by `Unit::report`, not through `diag/`:
  `-fdiagnostics-format=json` and the like are ignored.
- `constant.cpp` is a second evaluator beside `common/constant-arithmetic.h`.
- `println!` names glibc's `stdout`, so it does not link on macOS or with MSVC.

## Steps

What 1.49's `core` (85,270 lines) uses, counted by pattern:

| Construct | Uses | Files |
|---|---|---|
| `const fn` | 373 | 38 |
| `?Sized` | 286 | 35 |
| 128-bit integers | 261 | 24 |
| closures (`F: Fn..`) | 216 | 29 |
| `macro_rules!` | 172 | 40 |
| `mod` | 132 | 33 |
| lang items | 120 | 41 |
| `impl Trait` | 107 | 7 |
| `dyn` | 82 | 17 |
| associated constants | 64 | 11 |
| const generics | 63 | 6 |
| generic traits | 58 | 21 |
| `<T as Trait>` | 50 | 15 |
| specialization | 48 | 10 |

- **R0** (done): the subset above on the stand-in library.
- **R1** (done): modules, visibility and `use` with real paths, several files
  per crate; `cfg` and the attributes `core` has.  The stand-in is one hidden
  module of `core`, given on under the names programs use at the end of
  `prelude.cpp`; a real file replaces its part there.
- **R2** (done): `macro_rules!`.  All 171 definitions in 1.49's `core` are read
  without an error; most of their calls wait for R3.
- **R3**: generic traits, associated constants, `<T as Trait>`, `?Sized`,
  lang items in place of names known to `program.cpp`.  Then `marker.rs`,
  `clone.rs`, `cmp.rs`, `default.rs` and `ops/arith.rs` replace the stand-in's
  traits.
- **R4**: closures and the `Fn` traits; `option.rs`, `result.rs`, `mem`,
  `ptr`, and the iterators.
- **R5**: `const fn` evaluation, const generics, 128-bit integers; `num`,
  `slice`, `str`, `char`.
- **R6**: `dyn`, `fmt::Arguments`; `fmt`.  `prelude.cpp` is deleted.
- **R7**: `Drop`, `alloc` (`Box`, `Vec`, `String`) on `malloc`, then what of
  `std` is worth having.  Move and borrow checking is a project of its own.

## Tests

`vtest rust-run -O N` (`src/test/rust/run`): programs with their output and
exit status, at every level with VIR's verifier on.  `vtest rust-fail`
(`src/test/rust/fail`): diagnostics.  `vtest rust-depfile`: `-MD`.  The expected output of every program was
compared once, by hand, with rustc 1.101 nightly's; the tests run no other
compiler.
