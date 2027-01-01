# Rust front end

Open steps with an issue: [#2124](https://github.com/jdahlin/vroom/issues/2124), [#2125](https://github.com/jdahlin/vroom/issues/2125), [#2126](https://github.com/jdahlin/vroom/issues/2126), [#2127](https://github.com/jdahlin/vroom/issues/2127), [#2205](https://github.com/jdahlin/vroom/issues/2205).

`src/frontend/rust/` compiles Rust to VIR with the shared
`codegen::gen::FunctionBuilder`, as `v++ x.rs -o x`, `-c` or `-S`.  It is a
hobby project in the spirit of gccrs, not part of any release gate.

## Decisions

- **Reuse Rust's own library.**  The goal is to compile the `core` (then
  `alloc` and `std`) sources that rustc ships, not to write another one.
  `prelude.cpp` is a stand-in so that programs could run before that; it does
  not grow, and goes file by file.
- **How the library's files get here**: `src/scripts/fetch-testsuites.sh
  rust-src` unpacks them into `work/rust-src`, and `--sysroot=DIR` (rustc's
  meaning of it) names the directory with
  `lib/rustlib/src/rust/library/{core,alloc,std}/src`.  Beside them, in
  `vendor/`, it puts the three crates that std needs, at the versions of
  1.49's lock file: `hashbrown` 0.9.0, `libc` 0.2.79 and `cfg-if` 0.1.10.  A
  sysroot without them has `alloc` and a small `std` on it.  The files that
  compile are read from there, the rest is still the stand-in's or, for std,
  `standard.cpp`'s.  Without them the stand-in has its own version of
  their traits, so a program needs no sysroot.  An item of core that uses what
  is not supported yet, or names a type of a file that is not there, is left
  out without an error (`Parser::begin_item`, `Impl::names_missing`).
- **Edition 2024 for a program**, as `cargo new` has it; `--edition=2015`,
  `2018` or `2021` chooses another.  It decides how long the temporaries of a
  block's tail and of an `if let` live, for 2015 where paths begin, before 2021
  that a closure captures whole variables and that `[a, b].into_iter()` gives
  references.
  Nothing else follows it: a program is read as one of 2024 in all other
  respects.  That shows as an error, or as one that is missing: `$p:pat`
  matches `a | b`, `$e:expr` matches `const { }`, `TryFrom`, `TryInto` and `FromIterator` are in scope,
  `panic!("{}")` is a format string, `async` is no name, trait objects need
  `dyn`, a trait's parameters need names.  The library's own crates are always
  of theirs, 2018, and `libc` of 2015, under the same rules.
- **Library version 1.101**, which is followed as Rust goes on: the oracle by hand is the
  rustc of the same version, and rustc's own tests are that version's.  A new one replaces
  the one before; only one is supported.  `src/scripts/fetch-testsuites.sh rust-src` fetches
  it, with the crates that std needs, whose versions `compile.cpp` reads in its
  `library/Cargo.lock`.
- **Library version 1.49** beside it, the one gccrs works against: later ones use more
  unstable language (const traits, `rustc_intrinsic`, more specialization).
  `https://static.rust-lang.org/dist/rust-src-1.49.0.tar.gz`, SHA-256
  `474a0fd0c1da720eb9fa701c73ced702a7599eb265333a18c1b25feeb9566f8e`.  It is
  MIT or Apache-2.0; it is fetched, not copied into the tree.  What follows it closely is the
  protocol of `macro-server.cpp` (the order of the bridge's methods) and the wording of the errors:
  both are the Rust project's work, under the same licences.
- **Not rustc's compiled `libcore.rlib`**: generic functions are in its
  metadata as serialized MIR, in a format private to each rustc build.
- **VIR is extended only when a complete feature is blocked on it.**  So far
  that is its interpreter, which runs whole programs for constants (R5); the
  format and the back ends are as they were.

## How it works

Tokens, a syntax tree, a tree of modules with the items and imports each names
(`names.cpp`), then for each function
that is used and each set of generic arguments: checked (`checker.h`, results
kept in the tree) and lowered at once (`lower.h`).  So a generic function's
body is made only when it is instantiated, like a C++ template.  What nothing
instantiates is checked once at the end (`CrateLowering::check_unused`).

While it is, `T` is a type of its own (`TypeParameter` in `types.h`), whatever
type it stands for there: the body can use what `T`'s bounds say of it and no
more, as rustc checks it once for all.  So are a trait's `Self` and
`T::Item`, unless a bound says which type that is.  Once the body is checked,
`Checker::erase` puts in the types they stand for, which the lowering reads.
The stand-in library's own markers (`T: __Integer`) say of a parameter that it
is one of the language's types; such a one is that type in the body too.

Every path keeps the module it is written in, so it means the same wherever
its function is instantiated.  A block is a module of its own whose names hide
those around it.  Core is the first crate of every unit; `std` is another name
of it.

A trait's use is a `TraitRef`: the trait, Self and its other arguments.
`Program::find_impl` (`traits.cpp`) says that none, one or several impls fit
what is known of them so far; if one does, it fixes what was not known.  Auto
traits are not part of a trait object's type, so of alloc's pairs of impls that
differ in them alone (`From<E> for Box<dyn Error>` and `... + Send + Sync`) the
first is meant (`Program::may_have_twin`).  Where
several do, the instance or associated type stays open in the checker, which
asks again (`Checker::settle`) where it needs a type and at the end of the
function, before and after a number is taken to be `i32` or `f64`.

A closure is a type of its own (`ClosureType`): its body is checked in the
function around it, then `check-closures.cpp` finds what it captures and how,
and which of the `Fn` traits it has.  A capture is a place, as in the 2021
edition: a variable, and the steps to a field or through a pointer.  It is laid
out as a struct of the values or addresses captured, and its body is a function that takes that struct's
address.  `impl Trait` as a result is a type that hides the one the function's
body gives (`Program::hidden_type`), or for a trait's function the one that the
impl's returns (`Program::implemented_result`); in a parameter it is a generic.

`*x` of a type with `Deref` calls `deref`, or `deref_mut` where the place is
written to or borrowed as mutable.  A receiver, a field's owner or an indexed
value gets such a dereference as an implicit node of the tree; a coercion of a
reference keeps the calls in `Expression::steps`.

`?` of an `Option` or `Result` in a function that returns the same one is
lowered directly, with a call of `From::from` where the errors differ; any
other goes through core's `Try`.  `for` calls `into_iter` of what is not an
iterator itself.  Of several impls that fit, the most special one is meant, and
the others, in order, have the items it does not (`FoundImpl::general`); in a
crate with `#![feature(specialization)]` that is so without a `default` too.

`type A = impl B;` makes a function without a body (`Function::is_alias`) whose
opaque type it is.  A body that `#[define_opaque(A)]` names, or a function of
the same impl for an associated type, has an unknown type for it
(`Checker::opened_alias`); anything else asks for the check of such a body.

An associated constant is a function that returns its value.  `constant.cpp`
folds what it can of a constant's value; anything else (`evaluate.cpp`) is
lowered to VIR and run by VIR's interpreter (`vir::run_program`), with the
`const fn`s it calls.  A panic, an overflow, an endless loop or a bad access
there is E0080, reported at the constant.  What the run leaves in the result's
place is the constant: its bytes become data that every use copies or refers
to, and so does each value it has borrowed (`CrateLowering::keep`), which only
the types tell from numbers.  A constant of a generic impl is run once for each
set of arguments, after those it names.

A const generic argument is a type (`Type::Kind::Constant`), so it is unified,
mangled and instantiated as the others are.  A 128-bit integer is VIR's pair
of 64-bit halves, its division a call of compiler-rt's.

`(a, b) = e` is read as `{ let (v0, v1) = e; a = v0; b = v1; }`
(`parse-assignments.cpp`), as rustc does it, so nothing after the parser knows
of it but that such a pattern looks through no reference (`Pattern::is_assigned`).

A constructor that is not called (`map(Some)`) becomes the closure that calls
it.

What a function owns (`lower-drops.cpp`): the variables and temporaries with
destructors are scheduled in their scope, and every way out of it drops them,
the last one first.  What moves out of them is found before the function is
made (`find_moves`); a place, or a part of one, that something moves out of has
a flag in memory that says whether its value is still there.  A `Box` is known
to the compiler as far as Rust says: `*b` moves out of it, and its content is
dropped before it is freed.  A destructor's glue is a function for each type
(`Role::Drop`), which a vtable names too.

Atomics are VIR's own instructions, thread-locals are std's own for a system
without them in the linker, on `pthread_key_create`.

With 1.101's std a panic is std's own, `panicking.rs`: its hook, its payload, and
`_Unwind_RaiseException` in `panic_unwind`.  Each call that may panic while the
function has something to drop is an invoke (`FunctionLowering::unwinds_to`,
`lower-unwind.cpp`); the pads and what they drop, one chain for all that have the
same values, are made at the function's end.  What a half-done destructor or
assignment has left is a `Rest`.  std's `rust_eh_personality` reads the tables,
which have C++'s form.  `catch_unwind` is one invoke with a catch-all pad; a
panic in a pad, or out of an `extern "C"` function, ends the process.
`#[track_caller]` is a hidden last parameter (`CrateLowering::called_symbol`), also of
a closure and of what goes on with a coroutine (`Program::is_tracked_closure`).
Without a library, and with 1.49's or only `core`, `panic!` prints std's message
and ends the process with 101, in any thread.

The compiler knows core's items by their `#[lang]` or
`#[rustc_diagnostic_item]` name.  A function body of core that uses what is
not supported yet is an error only where the function is used.

A macro's call is matched token by token, all ways through a rule at once, as
rustc does (`parse-macros.cpp`); what it becomes is a run of tokens that the
parser reads in place of the call (`macros.cpp` writes them).  What `$e:expr`
matched stands there between two group tokens, so it stays one operand.  Each
token's `Location` names the expansion that wrote it: that is the hygiene of
variables and labels, what `$crate` means, and how a panic or an error finds
the call.  Function bodies are read after the crate's items, so that they may
call by path a macro defined further down.

- Fields are laid out by alignment, the largest first (behind an enum's tag, the
  smallest), and of those with the same the one with the largest niche first;
  the last field stays last where it may have no size.  `repr(C)` keeps the
  declared order.  Sizes tried against rustc's were all the same.  An
  enum has no tag where its largest variant has a scalar that is never some
  values (a reference, `NonZeroU32`, a `bool`, another enum's tag), enough for
  the other variants, whose fields lie before or behind it: `Option<&T>` is a
  pointer in memory and in an `extern "C"` call.  A variant that no value can be
  made of (`Err` of `Result<T, !>`) takes no room.  `repr(C)`
  enums have an `int` tag and a union behind it.
- A generic function that instantiates itself ends in an error after 128, a type or
  expression nested past a fixed depth in "not supported yet".
- Overflow panics at `-O0` and wraps from `-O1`, as rustc's debug and release
  builds; `-Coverflow-checks=on|off`, `-Cdebug-assertions=on|off`, `-Zcontract-checks=yes|no` and
  `-Cpanic=abort|unwind` are rustc's options, and so are `-Zub-checks=yes|no` (on with
  the assertions: what core's unsafe functions ask for, raw pointers that are null or not
  aligned, enums transmuted from other bits), `-Zfmt-debug=` and `-Zon-broken-pipe=`.  1.101's library is compiled as its
  release build is.  `extern crate libc;`, `test` and the others that are beside
  the library are found there.  Bounds and division are always checked.  Without 1.101's std a
  panic writes its message to stderr and exits with 101, without unwinding.
- Symbols are mangled by the v0 scheme, without back references or a crate
  hash.

### The library's image

rustc compiles a program against `core` and `std` that are compiled already; we read
their 710 files.  `-Zlibrary-image=FILE` (`library-image.h`) keeps what that gives:
the unit with the library in it, its names bound, is written to FILE from a fixed
range of addresses (`library-memory.h`), and the next compilation maps it there,
copy on write.  It is made again for another compiler, for other options that the
library's text can see (`LibraryImage::find_identity`: a new one of those has to be
added there) and when one of the files has changed.  A file that is new, where
`mod a;` found `a/mod.rs` before, is not noticed.  FILE is 420 MB for 1.101's library.

It needs a compiler linked at a fixed address, which is `vrustc` on Linux.  `v++` is not,
so that its addresses stay random; nor are the sanitizer builds, macOS's and Windows's, or a
program that has the compiler in it (`vtest`).  One compilation of a process at a time has
an image.  Elsewhere the option does nothing: the library is read.

`-Cincremental=DIR`, which cargo gives for the crates of the project itself, keeps the crates that
such a crate uses as well: `DIR/CRATE.crates` is the image of the library with them behind it, made
of the same options, files and programs of macros (`LibraryImage::keep_crates`).  A program of
macros is started again only when one of its macros is called.  An edit of a crate that another
one of the project uses makes the file of that one again.

### The library's object

`v++ --sysroot=DIR -Zbuild-library -O2 -c empty.rs -o std.o` compiles the library itself,
whatever the source is (`library-object.h`): 3.0 s and 5 MB for 1.101's, `test` and
`proc_macro` among it.  With
`-Zlibrary-object=std.o` a program declares what is in it, and is linked with it and
`--gc-sections`.  The object has what rustc's has:

- each function that is made once: neither generic nor `#[inline]`, nor with
  `#[rustc_inherit_overflow_checks]` or a result that is an `impl Trait`.  The program makes the others, with its own checks.
  The library's functions check what its release does; without the object they check what
  the program does.
- the library's statics.  A program has its own copy of one that is constant, as a
  constant of its may read it, and shares the others.  So the number of a block that has
  items follows from its place (`Unit::block_number`): `thread_local!` puts its static
  in one, and both sides have to name it the same.

A symbol in it says by which compiler, options and files it was made; for others it is
refused with an error.  `-Cpanic=abort` needs an object of its own.  A program with a
`#[global_allocator]`, a `#[panic_handler]`, an `#[alloc_error_handler]` or its own
implementation of an `#[eii]` compiles all of the library as before.  What the compiler
refuses (core's reflection of types, `breakpoint`) is undefined in the object.  A function
that is run at compile time is made in the program.  The object is read as ELF only.

Hello world with 1.101's library, x86-64 Linux, medians (2026-12-31; by a `v++` that was still
linked at a fixed address):

| | neither | image | image and object | rustc 1.101 |
|---|---|---|---|---|
| `-fsyntax-only` | 508 ms | 254 ms | 20 ms | 23 ms (`--emit=metadata`) |
| `-O0`, linked | 676 ms | 410 ms | 34 to 43 ms | 43 to 84 ms |
| `-O2`, linked | 906 ms | 638 ms | 36 to 40 ms | |

ripgrep (52 crates, one compilation) takes 11.8 s at `-O0` with neither and 10.1 s with both, at `-O2`
13.7 s and 12.5 s: the rest is its own crates.

### cargo

`vrustc` is a rustc for cargo: `RUSTC=vrustc cargo build`, `run`, `check` and `test`
work, with build scripts and crates of procedural macros, which are programs that it
compiles and that are run.  It is a program of its own beside `v++`
(`bin/vrustc/`, `command/rustc.h`).

A program and its crates are one compilation (above), and cargo asks for them one at a
time.  So the `.rlib` and `.rmeta` of a library are a record of how to compile it
(`command/crate-record.h`): its root file, edition, `cfg`s, the crates it uses by the files
of theirs, the linker's words, and the variables that `env!()` has in it.  The command
for a program reads them, and theirs, and compiles everything.

With `RUSTFLAGS="-Zlibrary-object=FILE"` (above) each crate is compiled once: its `.rlib` is an
archive of the record and of an object, which has the crate's functions and statics but for
those that are made where they are used: generic ones, `#[inline]` ones, and those whose result
is an `impl Trait`, as a closure in one is part of its type.  Of what the crate uses of others
only the names are in it.  Who uses the crate still reads its source, and declares what the
object has.

- A symbol in the object says by which compiler, library and options it was made
  (`library-object.h`).  A crate gets it only when all that it uses have theirs, so a program
  makes itself what the others have, and a static is in one object.  A program uses those
  that there are.
- A crate of somebody else's that cannot be compiled whole has no object, and nothing is said
  of it: the program that uses it says what it cannot do.
- The library's object has `proc_macro` and `test`, too: each has statics.
- The archive has what the crate's procedural macros said, too (`macro-answers.h`): the messages
  of each call's conversation with the macro's program.  Who uses the crate answers those again
  and does not ask the program, so a macro is run once, as with rustc.  Of 421 packages these
  were 490 000 questions, more than half of the time of the last crate.
- The metadata is told of when the object is done, so cargo starts a crate that uses it later
  than with rustc.

And:

- A library of the project is checked when cargo asks for it, so its errors are said there.
  What it uses of others is only declared there, their functions and Rust's.
  One that cargo gives `--cap-lints allow`, somebody else's, is only recorded when it is to
  have no object.
- Of the environment a record has what cargo sets (`CARGO_PKG_*`, `OUT_DIR`, ...) and the
  names that the sources write in `env!()` and `option_env!()`; the rest may be secret.
  A name put together by a macro (`env!(concat!(...))`) is not seen.
- The variables of the crate that calls it are what a procedural macro reads: the compiler
  sends them when the caller is another crate (`macro-program.cpp`).
- The library's sources are found from `--sysroot`, or from cargo's own place in its toolchain, which
  needs the component `rust-src`.  `-Zno-library` does without.
- With `RUSTFLAGS="-Zlibrary-image=FILE"` the library is read once and not by each command.

`cargo test` (`--tests --lib`, one job) of 20 of the packages that crates.io counts the most
downloads of gives what it gives with rustc for 18, `serde_json`, `itertools`, `hashbrown`,
`indexmap` and `memchr` among them.  Of `base64`'s, which are slow, 217 of 246 were run, with
the same result; `syn`'s cannot be built with rustc either.  With the library's image and object
the other 18 give the same, and take 0.7 to 2 times what they take with rustc
(`autocfg`, 4 times), and not up to 7.

ripgrep 14.1.1, 32 crates, 3 jobs, no optimization, s:

| | without objects | with | rustc |
| --- | --- | --- | --- |
| `cargo build` from nothing | 12 | 9.2 | 6.2 |
| ... after a change to its own crate | 9.3 | 2.9 | 0.4 |
| `cargo check` from nothing | - | 0.9 | 2.8 |

(rustc's 0.4 s is of its incremental cache: the file was only touched.)

A program that uses 14 crates, 421 packages, 2 jobs (rustc 4), no optimization, 4 cores
(2026-12-31):

| | objects only where all have one | those that there are | and macros' answers | rustc |
| --- | --- | --- | --- | --- |
| `cargo build` from nothing | 3 min 40 s | 3 min 1 s | 2 min 2 s | 1 min 14 s |
| the last crate | 65 s, 8.5 GB | 45 s, 6.8 GB | 17 s, 3.6 GB; 7 s, 2.8 GB with the crates kept | 1.0 s (incremental) |

18 of the packages have no object, as the front end refuses a generic function of theirs that
the program does not use.  Of the 17 s 7 are reading the packages' sources again, which
`-Cincremental` saves, for a file of 2.4 GB.  A body with items of its own is read when it is used,
as others are, but for one with an impl that may matter outside of it, and so is the value of a
constant or static that is longer than 8 tokens (`late-bodies.cpp`).  The
packages' tokens are given back when a package has been read, and what few expressions have is
beside them (`ExpressionMore`): an `Expression` is 352 bytes.

An impl or a method is looked for in a list by what its type is (`impl-index.cpp`), not in all of
the program's.  Of the 7 s 45 % are checking and lowering what the crate uses, 29 % generating
its code, 7 % the link, and no function is more than 3 %.

Open:
- The library's image and object are made by hand, and named by options.
- What is generic is made again in each crate that uses it, and nothing is kept of a crate that
  has changed.
- Warnings are not printed: the front end reports a lint where its level is an error.
- `dylib`, `cdylib`, `staticlib` and several `--crate-type`s at once are refused.
- `--emit=llvm-ir` and `asm` check the crate and write nothing, with a warning (build scripts ask so).
- `#[link(name = "z")]` in a crate links nothing; `-l`, which build scripts print, does.
- Another target than the host's was not tried.

## What works

Functions, structs, tuples, enums, arrays, slices, `str`, references, raw
pointers, function pointers, statics and constants; `match` with
exhaustiveness, `if let` chains, `let else`, `?`, labelled loops, `for` over
iterators; destructuring assignment, `(x, y) = (y, x)`; generics, traits with
default methods and associated types,
operator and comparison traits with any right side, `derive` of `Debug`,
`Clone`, `Copy`, `PartialEq`, `Eq`, `PartialOrd`, `Ord`;
`println!` and the like with all their options (`{:e}` only with core's `fmt`),
`format_args!`, `write!`, `assert!`, `panic!`, `matches!`, `dbg!`.

Trait objects: `dyn Trait` with arguments, associated types, supertraits and
auto traits, behind references and pointers; upcasting; closures as `dyn Fn`.

Generic traits, with defaults for their arguments; `<T as Trait>::name` and
`Trait::<A>::name`; associated constants, also in patterns and array lengths;
bounds with `Output = T`, `?Sized`, `for<'a>`; `where` clauses on any type;
supertraits with arguments; associated types with lifetimes,
`type I<'a> where Self: 'a`; the `Fn` traits for functions and pointers to
them.

Closures, with inferred captures and with `move`, as `Fn`, `FnMut` or `FnOnce`
and as function pointers; constructors as functions; `impl Trait` as a
parameter and a result, of a trait's functions too; unions; overloaded `Deref`
and `Index`; `?` with `From`; `for` with `IntoIterator`.

`const fn`, and constants, statics, array lengths and discriminants computed
by calls, loops and references; const generics with defaults and blocks as
arguments; `i128` and `u128`; slice patterns; ranges of every kind as values;
`let x;` with its value given later.

Destructors, in Rust's order: of variables, temporaries, parts of values, what
is assigned over, and what moves in some branches only; `ManuallyDrop`,
`drop_in_place`.  Structs whose last field has no size.

With `--sysroot` also what core's own `Option`, `Result`, `mem`, `ptr`,
iterators, numbers (parsing of floats too), `char`, `str` and slices (sorting
too) have, except for the items named under the known gaps; and alloc's:
`Box`, `Vec`, `String`, `Rc`, `Arc`, `Cow`, `format!`, `BTreeMap`, `VecDeque`,
`BinaryHeap`, `LinkedList`, `sort`.  With the vendored crates also std's own:
`HashMap`, `io`, `fs`, `path`, `env`, `process`, `net`, `thread`, `sync` with
`mpsc`, `time`, `error`; `main` that returns a `Result`; `derive` of `Default`
and `Hash`.  `extern crate`, `extern "C"` functions and variables.  This is
1.49's library: what later versions added is not there.

Modules, inline and in files (`#[path]` too); `use` with lists, globs, renames
and re-exports; items and `use` in blocks; visibility of items, fields and
methods; trait methods only where the trait is in scope; `cfg`, `cfg_attr`
and `cfg!`.  `-MD` lists the modules' files.

A library crate: `--crate-type=lib` asks for no `main`.  What is not generic is
compiled, the rest is checked for any type.  `--cfg NAME` and
`--cfg 'NAME="VALUE"'` are the conditions, as rustc has them; Cargo's feature
`std` is `--cfg 'feature="std"'`.  `--extern NAME=lib.rs` compiles another crate
from its source with this one (R8, step 1).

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
- a macro given on by `use` is visible wherever its module is.  The compiler's own
  (`core::format_args!`) can be named by a path or a `use` too.

**Procedural macros.**  A crate of them is a program:
`v++ --crate-type=proc-macro m.rs -o m`, and `--extern m=m` names it where they are
used (a value that does not end in `.rs` is a program).  `macro-program.cpp` adds the
part that serves to the crate, as Rust text; the compiler starts the program once,
asks it for the list of its macros and sends it each call.  `macro-server.cpp` answers
what the macro asks meanwhile, by rustc's own bridge, whose methods go by number: the
macro crate's `proc_macro` is the library's, unchanged.  A program and the compiler
must therefore have the same `--sysroot`, and it is 1.101's.
Bang macros, attributes (on items, on what is in traits, impls and `extern` blocks, on
statements) and derives with their helper attributes; `Span::call_site`, `mixed_site`,
`def_site`, `source_text`, `join`; `quote!` (`quote.cpp`).  What a derive is given has
gone through `cfg` (`configure.cpp`).  Text is laid out in lines as by rustc's printer
(`print-tokens.cpp`), for `stringify!` too.  Not there:

- attributes on expressions; `#![cfg(false)]` inside a function that a derive is given;
- `TokenStream::expand_expr` (it answers with an error) and `tracked` variables;
- items that a macro names at its definition's site clash with the caller's (so do
  those of a `macro` item);
- an identifier that is not in Unicode's normal form C is not made so;
- the signature of a macro's function is not checked; `--test` of a crate of macros;
- Windows as the host.

**Moves and loans.**  Each body, and each closure's, has a flow graph (`flow.cpp`).
`moves.cpp` finds a use of what is moved, partly moved or not initialized, an
assignment to what is not `mut` and a mutable borrow of what may not be changed.
`loans.cpp` finds what a reference that is used later forbids (E0373, E0499, E0500 to
E0506, E0515, E0597, E0713, E0716), as Rust's RFC 2094 does it: every lifetime in a
type is a region (`regions.cpp`), a use, a call's signature and an annotation say which
outlives which, a loan is there where a region that it reaches is live, and a type's
own parameters say how they vary (`variances.cpp`, which also finds one that nothing
uses, E0392).  It costs regex no time that can be measured.  A guard moves nothing that
its pattern binds and changes nothing that the patterns ask of (E0507, E0510); a union's
fields are moved and given a value together.  471 of the 659 of rustc's tests that ask
for one of these errors match.

`outlives.cpp` finds what is asked of a lifetime or a type parameter that the signature
does not say ("lifetime may not live long enough", E0309 to E0311, E0521, E0621, E0700),
in functions, and in the types of a struct's fields and an impl's associated types
(E0477, E0478, E0491).  290 of the 499 tests that ask for one of them match.  A
closure is checked with the regions of the function around it, when the flow graph
meets it; what it asks of those is then the function's to show.  A bound on a trait is
proved with its lifetimes, by the impl or the bound that is found ("implementation of
`A` is not general enough"), and what is written `for<'a>` is so for each 'a
(`placeholders.cpp`).
Not done:
- what a coroutine's `resume` and `yield` ask of the lifetimes around it;
- what an impl's functions, constants and `where` clauses ask for;
- a closure takes only the parts that its patterns name, but not where a pattern looks
  through a reference (`match x { [] => ... }` of an `x: &mut [T]` takes `x`), nor
  where one part is moved into it and another is not: valid code is refused;
- `&{ f(); 8 }` is there for good in Rust, and refused here: a block is only
  promoted if a value is all that is in it;
- loans held by `static mut`, and across a `yield` (E0626).
- valid code that is still refused, of rustc's own tests: `borrowck/alias-liveness/rtn-static.rs`
  (E0505), `closures/2229_closure_analysis/deref-mut-in-pattern.rs` (E0506),
  `reachable/type_ascribe_never_field.rs` (E0381), `methods/leak-check-disquality.rs`,
  `imports/ambiguous-panic-pick-core.rs` (E0716: std's `panic!` is taken for core's).

An item of an inner block does not hide a variable of the same name outside it, as it
does in Rust.

**What a type is written with.**  A type in a signature, a field, an impl or a body
has what its own bounds ask for (`wellformed.cpp`), and an auto trait holds for a
type if it holds for all it is made of, unless an impl says so or `impl !A` denies it
(`auto-traits.cpp`).  Neither is asked of the library's own bodies.
An item of an impl asks for no more than the trait's does (`stricter.cpp`, E0276), and
has the same lifetime parameters (E0195).  What a `self` is leads to `Self` (E0307), and
an `impl A` is only where the reference has it (E0562, E0666).

What only a nightly rustc has, as rustc's own tests use it, asks for its
`#![feature]` where it is written, compiled or not (`gates.cpp`, E0658).  The
library's own unstable items ask for theirs (`stability.cpp`), and an unstable method
is passed over when there is another; 1.49's library is not asked, since it has not
promised what the language of today uses.  Not asked yet: `offset_of!` of an enum and
some attributes.  What an attribute may be on, how often and with which arguments is
one table, taken from the reference's answers (`attributes.cpp`; a cfg's condition,
`#[repr]`, `#[link]` and lint names in `attribute-arguments.cpp`).  A macro is found while the crate is read;
that it could be another one when all of it is there is E0659 (`ambiguous.cpp`).  There are: `macro` items, trait aliases, `auto trait` and negative impls,
`const trait`, `extern type`, `super let` and `pin!`, `try` blocks, `do yeet`,
`x.match { }`, `box p`, `deref!(p)` and the patterns of `deref_patterns`,
`linkage`, `#[thread_local]`, `#[global_allocator]`, specialization with
`default impl`, defaults of associated types, `type A = impl B`, the Fn traits
implemented by hand, `#[requires]` and `#[ensures]` (`-Zcontract-checks=yes`),
`repr(simd)` with `core::intrinsics::simd` (one instruction where there is one,
`lower-lane-registers.cpp`, else each lane by itself, `lower-vectors.cpp`),
`repr(i128)` enums.  `become` (`tail-calls.cpp`).

**Constants.**  What a constant, a static or a `const fn` may call is asked where the
body is checked (`constness.cpp`): a function that is not `const` is E0015, and a trait's
method needs an `impl const`, a `const` bound or, in what is itself only sometimes
`const`, a `[const]` one (E0277).  A value whose destructor is not `const` may not be
dropped there (E0493), and one that is runs when the constant is made.
`constant-borrows.cpp` refuses a reference in a constant's value through which it could
change (E0492, E0764).

**Impls.**  Two impls of a type do not both have a name (E0592), and an impl for less
replaces only what the one for more says is `default` (E0520, `overlaps.cpp`).  A
reserved impl (`From<!>`) only stands in the way of others.

**Lints.**  Only what is an error is said: a lint at `deny` or `forbid`, by its default, an
attribute (`#![deny(unused)]`) or an option (`--deny LINT`, `--forbid`, `--force-warn`,
`--cap-lints`).  They are rows of `lints.cpp`; those with a file of their own are the
names' style (`names-style.cpp`), `unused_must_use` (`must-use.cpp`), `dead_code`
(`dead-code.cpp`), unused variables (`unused.cpp`), `unused_parens`
(`unused-parentheses.cpp`), comparisons, drops and macros without effect or use
(`useless.cpp`), `improper_ctypes` (`foreign-types.cpp`), imports that nothing uses
(`unused-imports.cpp`), lifetimes that are named for nothing (`lifetimes.cpp`),
`unconditional_recursion` (`recursion.cpp`), values that are dropped at once
(`discarded.cpp`), a macro's variables (`macro-variables.cpp`), and what later editions
take otherwise: names and paths (`editions.cpp`) and what a closure captures
(`newer-captures.cpp`).  Of a name that rustc has and vroom has not nothing is said; those that
rustc renamed, removed or never had are lints of their own (`lint-names.cpp`).

A type that nothing says is an error where it is best written: `annotations.cpp` weighs the
`let`s, parameters, results and generic arguments that have it, as rustc does.  A bound of a function
that does not hold is said at the argument that it is about (`blamed.cpp`).

Lifetimes are names that are looked up, declared once and counted (`lifetimes.cpp`):
one that is undeclared, hides another or is left out where nothing says which it is,
is an error.  A type does not have them: a body's regions are beside its types.

rustc 1.97's own tests of `tests/ui` that are to run (`//@ run-pass`), by hand
with 1.97's library (not measured again yet with 1.101's): 3689 of 3884 pass, and 79 are for
other targets or for LLVM.  80 are refused
and 36 misbehave: 12 ask for a bug of LLVM (`equal-pointers-unequal`), 6 fail with
rustc in the same container too.  Of those that are to panic or crash 281 of 306 pass
and 22 are for others.

Of the 11478 cases, a test for each of its revisions, that are to be refused, 6971 give
exactly the errors that are marked, on the same lines with the same codes; 1400 are
still accepted, most of them for a bound, a lifetime or two impls that overlap.

Behind a syntax error the rest of its block, list or `match` is left out and all that
is outside is read and checked, as rustc does it (`recover.cpp`; the test is
`src/test/rust/fail/recovery.rs`).  Only an error between two items, and a mark of a merge,
end it.  Not as rustc does it: a parameter that is declared twice is also said to be
unused, and an `if` without `else` in a macro is E0317 where rustc has E0308.

Of the 4782 that are only to compile (4104 `check-pass`, 678 `build-pass`), 4275 pass
and 198 are for others.  Of all the valid programs 388 were refused at that
measurement; 73 of them use no nightly feature or `-Z` option, and 17 of those have
passed since.  What is left of these: macro hygiene between crates, `--explain`, stack
slots over the backend's limits, nesting deeper than the parser takes, names that are
the same after Unicode normalization, and a few single ones (the SIMD types of
`core::arch` were among them; they are there now).  Two crash (`normalize-opaque-with-bound-vars.rs` in
`async-await/in-trait`, `const-generics/issues/issue-83288.rs`).  Three that are to be
refused do not end: `traits/next-solver/overflow/recursive-self-normalization{,-2}.rs`
and `impl-trait/associated-type-cycle.rs`.  Of the first, the gaps with
most tests are associated types with parameters, inherent associated types and
`#![no_core]`.

Macros have `$$`, `${count(x)}` and the other expressions of RFC 3086, rules
that are attributes and derives (`parse-attribute-macros.cpp`), and comments
that document as `#[doc]`.  Fragments are matched by their edition's rules.

`reuse a::b as c { block }` (`fn_delegation`): a function with `a::b`'s signature that
calls it, also `reuse a::{b, c}`, `reuse Trait::*` in an impl and `reuse impl Trait for
S`.  Once names are bound `delegation.cpp` finds the function called, copies the syntax
of its signature with the generics that nothing is given for, and makes the body; the
block, the first argument, is borrowed as a method's receiver is.  Not refused: `reuse`
that is left out by a `cfg` but could not be there, and an argument of the wrong count
where a glob makes a function twice.

`unsafe extern "C" fn f(mut ap: ...)` (`c_variadic`): `ap` is a `VaList` made first in
the body, `next_arg` is the C front end's `va_arg`, and C gets a list's address.  In a
constant VIR's interpreter has every unnamed argument in memory.  Not refused there:
reading more arguments than were passed, or one of another type.

A constant that allocates (`const_allocate`, on which `ThinBox` stands) has a heap in
VIR's interpreter; what `const_make_global` was given becomes data.  An error in a
constant is at the expression of its own body that failed, as rustc's is.

`field_of!(T, a)` is core's `FieldRepresentingType` with the field's numbers, and the
compiler says what its `Field` is (`field-types.cpp`).  A value of a `Reborrow` type is
copied where one is wanted and lent while the copy is there; `CoerceShared` gives
the shared form's bits (`Adjustment::Share`).

`#[eii(name)]` on a function or static (`extern_item_impls`): an item marked with
`#[name]`, of any crate, is its body or value (`parse-implementable.cpp`,
`implementable.cpp`).  All crates are compiled together, so a call is of the
implementation itself; in a library alone it is an undefined symbol.

`asm!`, `global_asm!` and `naked_asm!` (`parse-assembly.cpp`, `registers.cpp`,
`lower-assembly.cpp`; tests `run/asm-*`, `fail/assembly*`), for x86-64 and arm64: a call of
a function of core's, `(out, ..) = __asm((in, ..))`, with the template beside it.
Lowering chooses every register, so the back end gets the text with registers,
constants and symbols' names in it and prints it as it is.  A `label { }` is a branch
on a number that the call gives.  `global_asm!` is the body of a function without a
name, and it and a `#[naked]` one are only text, outside every function.  Not there:
`options(may_unwind)` where a panic unwinds (refused), an operand in a mask register
(`kreg`), a value of 32 bytes beside a label, and the warnings about a register's
part and about `.intel_syntax`.  Accepted, though it is wrong: an unsafe operation in a
`label { }` whose `asm!` is in an `unsafe { }`.

A `#[panic_handler]` and an `#[alloc_error_handler]` are what a panic and an allocation
that fails call (`of_handlers` in `lower.cpp`), with 1.101's library.  `#![no_std]` does no
more than allow them: std's names stay in scope, and that a program has no handler is
not said.  Nor is a handler whose parameter's lifetimes are wrong refused.

Refused with an error at the construct:
`const { }` in a pattern, and in a
closure a pattern or a struct's `..base` that takes a part of a captured place
and leaves another that has a destructor.

## Known gaps

Found by a review of the first version, not fixed yet:

- E0080 for a `panic!` does not give the panic's message.
- A constant cannot be evaluated if it calls a function of the C library that does
  more than copy, convert or round.
- Valid programs of stable Rust that are refused: a `ref` pattern's constant that would
  have to be a static (`let N(ref x) = N(7); x`), and an impl whose header asks for
  itself (`impl A<<B as C<Self>>::D> for E`, `traits/issue-90662-projection-caching.rs`),
  and nalgebra's pattern of an allocator that is found by the product of two
  dimensions (`traits/issue-66768.rs`: E0277).
- Constants that rustc refuses, most of them through `unsafe`, are accepted: an
  access outside one local that hits another, a use of memory whose block or
  function has ended, memory never written (it reads as 0: the interpreter knows that a byte was not written, but not whether it is one of the value or of its padding, which a small
  struct's words have too), a `bool` or `char`
  no value of the type has, an address turned into an integer, a misaligned
  access, a read of a `static mut`, `to_int_unchecked` of what does not fit.
- An item of core that is left out (above) says so only when it is named.  Where a
  method or an `impl` that is there is found in its place, the program compiles and
  calls that one.  No such case is known.
- An address 2^28 bytes or more into a static is refused in a constant.
- In a constant, references to an array and to its element, or to a struct and
  to its field, are to separate copies, and so are those in `[&f(4); 3]`.
- std's own files are read for Linux alone.  For Windows an error in its
  `sys/windows` ends the compile, and macOS was not tried.
- Without 1.101's std a panic in a thread ends the whole process, there are no
  panic hooks, and nothing is dropped as a panic leaves a function.  With it a
  backtrace has the functions' names (`backtrace_rs` in `standard.cpp` reads the
  program's symbols), not their files and lines: those take debug information.
- `dyn A` and `dyn A + Send` are one type: a `dyn` has every auto trait, so
  sending a `Box<dyn A>` to a thread is accepted, impls for `Box<dyn A>` and
  `Box<dyn A + Send>` conflict, and the two have one `TypeId` and one name.
  The stand-in library's `Send` and `Sync` hold for every type.
- An associated type with type parameters, `type Of<T>;`, is refused.
- `dyn` of a trait whose associated type has a lifetime is accepted if the type
  is given (E0038).  An `impl A` result of an impl may have more than the
  trait's in a call through the impl's own type; here it has the trait's.
- A function that returns its own `impl A`, `return f(n - 1)` in `f`, is
  refused with E0308.  `-> impl Into<impl Display>` is accepted (E0666).
- A `where` clause on an associated type is not checked where it is used
  (E0277).
- What an impl returns for its trait's `impl A` is found again each time a type
  is erased; `Type::hidden` could keep it (`Program::implemented_result`).
- A receiver such as `self: u32` is accepted (E0307).
- A branch's temporary with a destructor that outlives the branch is refused:
  `let w = if c { &make(1) } else { &make(2) };`.
- An assignment to a unit struct, `U = U` or as a part of one that destructures,
  `(U, a) = (U, 1)`, is refused with E0070.
- Each `return`, `?` or `break` has its own copy of the destructors it runs, so
  the code and the compile time of a function are quadratic in its variables
  with destructors, each followed by an exit: 800 take 1.3 s and 600 MB at
  `-O0`.
- Compile time, 2026-12-25, 1.97's library, 4 cores, the best of three, against
  rustc 1.97 (its crates one after the other; it has the library compiled
  already, and compiles all of a crate, not what is used):

  | program | level | ours | rustc | rustc's CPU time |
  |---|---|---|---|---|
  | `println!` | `-O0` | 0.64 s | 0.06 s | |
  | `println!` | `-O1` | 0.74 s | 0.06 s | |
  | `regex` and its crates | `-O0` | 6.0 s | 4.7 s | 6.1 s |
  | `regex` and its crates | `-O1` | 8.3 s | 10.8 s | 24 s |
  | `regex` and its crates | `-O2` | 8.3 s | 12.5 s | 28 s |

  The library is parsed and lowered for each program, and one thread generates
  the code.  What is made is slower than rustc's: a sieve and a `HashMap` take
  0.6 s and 0.2 s from `-O1`, a few searches with `regex` 53 ms and 19 ms.
  `#[inline]` is not looked at.
- Derives on a struct whose last field has no size, and patterns that take it
  apart, are not supported.
- A destructor that a constant would run is refused (E0493) where it runs, or
  where code that is made is certain to run it.  So these are accepted: a
  generic `const fn`, also one that is called, if its argument has no
  destructor; a branch that is not taken; and in a `const fn` that no constant
  uses, a value that is an enum or that some path moves, all or a part of.
- A pattern of several alternatives that takes a value with a destructor
  cannot have a guard in every form that Rust allows.
- `[x; 0]` does not evaluate `x` in a static.  `&(1i32 << 40)` is an error under
  `#![allow(arithmetic_overflow)]` too.
- `struct S<const N: u32 = 7>;` and `let s: S = S;` is E0282; the default is used
  where `S` is written as a type.
- `impl Drop for D<u8>` is accepted (E0366).
- Without `--sysroot`, `{:?}` does not escape characters such as `\u{200b}`.
  With it, numbers and text are written as 1.49 did: `{:?}` of a float has no
  exponent, `-0.0` is `0`, `{:.0}` of 0.5 is `1`; `{:?}` of `"it's\0"` is
  `"it\'s\u{0}"` (now `"it's\0"`), and of `'"'` it is `'\"'` (now `'"'`).
- Without `--sysroot`, `{:?}` of a float such as 0.00001 is `0.00001`, rustc's
  `1e-5`.
- Of a supertrait that a trait has twice (`trait X: C<u8> + C<u16>`), a trait
  object has only the first: `<dyn X as C<u16>>::c(x)` and the upcast to
  `&dyn C<u16>` are refused.
- `vir::ContextScope` is not restored when `job_fail` leaves it by `longjmp`
  (found by reading; the compile ends there).
- `x + 1` where `x` is a `!` is accepted (rustc: E0277).
- A large literal without a suffix under a cast is typed `i32` in an array's
  length or a discriminant.
- An or-pattern inside an or-pattern gives a wrong E0408.
- No tests for deep `else if` and `&&` chains (tried by hand).
- `v++ -E x.rs` exits with 0 without doing anything.
- `cfg` on a closure's parameter, on one of a type `fn(..)` and on `&self` is
  refused.  A parameter that `cfg` leaves out keeps the hidden generic of its
  `impl A`.  `[#[cfg(any())] 1 + 2, 5]` leaves out the sum (rustc: an error).
- A struct with generics that contains itself, `R<T>(T, Option<R<T>>)`, is
  accepted if nothing uses it (E0072).
- A generic function whose constants fail for one instance is reported for that
  one only.
- A `break` or a match guard among the operands of an expression, and types
  nested in ways core does not use, have few tests with destructors.
- `pub use t::T as _` is lost through a glob import; next to `use x::*`, a
  `pub use x::*` leaves the names private.
- `S { a: 5, ..base }` with a private field in `base`, `cfg(not(a, b))`, two
  `#[no_mangle]` functions of one name, and a source text that is not UTF-8
  are accepted; one that begins with a byte order mark is refused.
- In a matcher, a doc comment is not `#[doc = $l:literal]`, `$p:path` accepts
  what begins with `<`, and `$d:path` cannot be derived.
- `println!(concat!("{", "x}"))` names the variable `x`; rustc refuses it.
- A macro's call may become 4 million tokens, for which the compiler uses 1 to
  2 GB of memory.
- A trait's or an impl's own bounds are checked where it is used, not where it
  is written.
- A call that several impls fit is E0282, rustc's E0283.  `a.f() == 2u8` takes
  `f`'s type from the right side, where rustc wants it stated.
- Two impls overlap only if the types have the bounds today; rustc also
  refuses what another crate could add.  Of what `derive(Copy)` needs, the
  fields of a struct with generics are not checked.
- Bounds each of which asks for two more, 15 types deep or more, are E0275
  after 65,536 steps; rustc remembers the answers and goes on.
- `<` of a tuple calls the elements' `partial_cmp`, never their own `lt`, and
  `.ne()` of one, unlike `!=`, their `eq`.
- Without `--sysroot` these are missing: `&T: Add` as a bound for numbers,
  `From` between numbers, `TryFrom`, `size_of_val`, `needs_drop`, an array's
  `into_iter`, and `a[r]` where the range `r` is a value or `a` a `str`.
- A member that is left out of an impl of core, because it uses what is not
  supported, leaves a trait's default in its place without a word, and an impl
  of core that names something left out is off for the rest of the compile.
  No program is known that shows either.
- `break f` and `break g` of different functions are accepted, where rustc
  refuses them.
- Without `--sysroot`, `Pin`, `Cell` and `Hash` are not there.
- The fields of a union with generics may be anything.
- A static's whole image is allocated in the compiler, however large.
- Diagnostics are printed by `Unit::report`, not through `diag/`:
  `-fdiagnostics-format=json` and the like are ignored.
- `constant.cpp` is a second evaluator beside `common/constant-arithmetic.h`.
- `println!` names glibc's `stdout`, so it does not link on macOS or with MSVC.
- What 1.101's nightly tests use and is not there: `#[rustc_splat]`, view types,
  `#[derive(Reborrow, CoerceShared)]` and other cases of `reborrow`, `unsized_fn_params`,
  pinned places (`pin_ergonomics`), the reflection of `type_info`, `extern "tail"` and
  other calling conventions, `offload` and automatic differentiation,
  `#[rustc_force_inline]`, atomics of 16 bytes,
  `@shell:` files of arguments, `k#name`, and answers that only the
  next trait solver, Polonius or alias liveness gives.
- An error in a generic `const fn` that only an instance has (E0493) is not reported
  if that instance is checked first.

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
- **R3** (done): generic traits, associated constants, `<T as Trait>`,
  `?Sized`, lang items in place of names known to `program.cpp` (three stay,
  which 1.49 gives no such name: `Eq`, `Display`, `Iterator`).  With
  `--sysroot`, `internal_macros.rs`, `marker.rs`, `clone.rs`, `cmp.rs`,
  `default.rs` and `ops/{arith,bit,function}.rs` are core's own.
- **R4** (done): closures and `impl Trait`; unions, specialization and
  overloaded `Deref`.  With `--sysroot`, `option.rs`, `result.rs`, `unit.rs`,
  `intrinsics.rs`, `hint.rs`, `num/error.rs` and all of `mem`, `ptr`,
  `convert`, `ops` and `iter` are core's own too.
- **R5** (done): `const fn` evaluation, const generics, 128-bit integers;
  slice patterns, `Index` of any type, destructors of variables that do not
  move (`sort_unstable` needs them).  With `--sysroot`, `num`, `slice`, `str`,
  `char`, `unicode`, `array`, `ascii`, `borrow` and `hash` are core's own too;
  what the stand-in still gives there is `fmt`, and what `std` or `alloc` add
  (`sort`, the float functions of the C library).
- **R6** (done but for the stand-in): trait objects, with upcasting; `format_args!`
  is a `fmt::Arguments`, and printing, panics and assertions are `macro_rules!`
  of the library on it.  With `--sysroot`, `fmt` and `cell` are core's own.
  `prelude.cpp` is not deleted.  About 450 lines of it are what core's files
  leave to `std` and the compiler: the macros, intrinsics, output and panics,
  the float functions.  The other 1,500 stand in for core without `--sysroot`,
  which is all that CI can run: it does not fetch core's sources.  They go when
  it does.
- **R7** (done): `Drop` of values that move; `alloc` and `std` from Rust's own
  files, with the crates they need; atomics, threads and thread-locals;
  closures that capture places; moves and loans.  Unwinding is a project of its
  own (VIR has what C++ needs for it, PLAN-vir-eh.md).

- **R8** (next): crates from crates.io, each passing its own tests.  The first
  goal is `regex` with the crates it needs (`memchr`, `aho-corasick`,
  `regex-syntax`, `regex-automata`), the second `ripgrep`.  rustc is the far
  end of the same road: it needs its own library, procedural macros and a
  backend of its own on top of what these do.  30 crates were compiled alone,
  without their tests, as libraries of the edition they name, with
  `--cfg 'feature="std"'` and `"alloc"`: 18 have no error (adler2, arrayvec,
  base64, bitflags, byteorder, either, equivalent, fastrand, fnv, heck, hex,
  itoa, lexopt, percent-encoding, ryu, smallvec, strsim, textwrap).  Each of
  the 18, with a small `main` added by hand, printed what it does with rustc,
  at `-O0` and `-O2`; step 3 has what their own tests say.  The steps:
  1. (done) `--extern NAME=lib.rs`: several crates from source in one compile,
     a crate after those it uses, each with its edition (`--extern-edition
     NAME=2018`) and its conditions (`--extern-cfg 'NAME=feature="std"'`); an
     option after `--extern` is for the crate it names.  `--extern-option
     NAME=-Coverflow-checks=off` and the like give it options of its own: what
     it checks, else as the program, `--remap-path-prefix`, else none, and
     `--crate-name=`, for one that is known by another name because there are two
     versions of it: what `module_path!()` and `type_name` say.  A
     generic or `#[inline]` function checks what the function that asks for it
     does (`CrateLowering::with_checks`), so that it may be there more than
     once; a destructor's glue, an object's table and a generic function that
     returns an `impl Trait` are as the program.  All crates have one `-O`.  There is no `.rlib`:
     the crates are compiled anew with each program.  The 18 crates as crates
     of their own, with the same `main`, print what they do with rustc at
     `-O1`; `miniz_oxide` with `adler2` does at every level.  bstr, crc32fast
     (with `cfg-if`), hashbrown and semver compile; no program has been run
     with them.  `--extern-use USER=NAME=CRATE` says
     which crates a crate knows, and by what names (`crate` is the program's own;
     without it, all), so that two versions of one crate may be in a program;
     `--extern-env NAME=VARIABLE=VALUE` is what `env!()` has there.  Known gaps:  Accepted, where rustc refuses it: an `impl` of another crate's
     trait for another crate's type; an inherent `impl` for another crate's type
     (E0116); what `#[non_exhaustive]` forbids outside its crate (E0004, E0638,
     E0639).  An older edition is not followed in: `TryFrom`, `TryInto` and
     `FromIterator`, in the prelude only from 2021; `async`, `await`, `dyn` and
     `try` as names in 2015.  `module_path!()` is an error in
     every crate.
  2. The library of a newer Rust than 1.49.  Until then `newer_sources`
     (`prelude.cpp`) adds to its modules what a crate was found to need:
     `ptr::addr_of!`, `core::panic::UnwindSafe`, `u8::try_from(char)`,
     `Vec::retain_mut`, and `Vec::retain` in the order it drops in since.  With them regex-syntax, regex-automata and regex
     compile: a program with some 20 patterns, five of them over 285 kB of
     text, prints what it does with rustc at every level (by hand; 0.08 s at
     `-O1`, rustc's `-O`
     0.03 s).  Still missing: for indexmap slices indexed by `(Bound, Bound)`.
     Begun with 1.101's (a `--sysroot` of it is told by `library/core/src/range.rs`;
     its root is `newer_core_modules` in `prelude.cpp`, where ours of 1.49 is
     `core_modules`).  Every file of its `core` and `alloc` that the roots
     name is parsed, bodies apart, which are read where they are used, and
     `core`'s names bind.  Programs that need only `core` and `alloc` run with
     it, formatting, collections and constants included: every one of the
     suite's, 121 (by hand, at `-O0`).  `std` is read too, with its `libc`, `hashbrown`
     and `backtrace` (`std_detect` is ours, in `arch.cpp`; its root is `newer_full_modules` in
     `standard.cpp`): the
     suite's 23 programs that need it run, files, processes and the test harness
     among them (by hand, at `-O0`).  The own
     tests of 20 crates end with it as with 1.49's, and so does a program with
     regex (at `-O0` and `-O1`).
     1.49's stays until every test and crate here passes
     with it, and then goes, with `newer_sources`.
     `core::arch` for x86-64 is the library's own up to AVX2, FMA, F16C, AES, SHA,
     BMI, SSE4a and TBM: the 954 unit tests that come with it pass at `-O0` and
     `-O2`, and with their constants evaluated too (made into one program by hand;
     TBM's 20 are only compiled, as no CPU or emulator here has it).
     `core::simd` and `std::simd` are the library's own, on x86-64 and arm64; they are read
     only for a crate with `#![feature(portable_simd)]` (they are 2 % of a small
     program's compile).  All of the 16 000 tests that come with them pass at `-O0` and `-O2`
     (by hand, with a small stand-in for the `proptest` crate).
     `f16` is its 16 bits, calculated as an `f32`; its conversions are functions of
     `prelude.cpp`, not yet F16C's or arm64's instructions.
     `f128` is its 16 bytes, as a `u128` is (`lower-quads.cpp`); what it is
     calculated with is Rust text (`prelude-quads.cpp`), for a program and a
     constant alike.  By hand, its results are rustc's for 80 000 random operands,
     on x86-64 and arm64; `sin` and its like are glibc's `sinf128`, so Linux only.
     Left out so far: an `f16` by value in an `extern "C"` function or `asm!`,
     `core::arch`'s files past AVX-512F, `core::arch` of arm64,
     atomics of 16 bytes (but `cmpxchg16b`), and an async function.
  3. `#[test]` and its harness (done: `--test`, `testing.cpp`).  Of rustc's
     options there are `--list`, `--exact`, `--skip`, `--ignored`,
     `--include-ignored`, `--show-output`, `--test-threads` (and
     `RUST_TEST_THREADS`), `--format=pretty|terse|json` and `-q`.  With them
     the output is rustc's but for the thread's number in a panic, the
     name of a thread that a test starts, and `-q`, which does not begin a new
     line after so many tests; with 1.49's library, or none, it does not say how
     long it took.  `--ignored` with `--include-ignored` is no error.
     Each test runs in a process of its own.
     `#[test_case]`, `#![test_runner]` and `#![reexport_test_harness_main]` are
     there; `#[test]` beside a runner of the crate's own is not.
     Tests that return a value need the library.  Not there: `#[bench]` (left
     out), `--nocapture` as the test runs (it is printed when it ends), Windows.
     By hand, the crates' own tests with `-O0`, against rustc's results.  The same:
     aho-corasick 163 (its unit tests), regex-syntax 144, heck 111, strsim 96,
     bitflags 39, unicode-width 34, semver 34, ryu 22, lexopt 19, fastrand 13,
     itoa 10, either 7, adler2, base64 and textwrap 6 each, and fnv.  Of smallvec's
     63, 57 pass: five ask `catch_unwind` for a panic, and `test_size` wants an
     enum's variant to lie beside another's niche, where rustc puts it.  With
     `quickcheck` 1.0.3 and what it needs (`rand` 0.8.5, `rand_core`,
     `getrandom`, `libc` 0.2.155, `cfg-if`) memchr's 141 pass too (`-O1`, `-O2`).
     They take 50 s of processor time, rustc's `-O` 13 s: not looked into.  Left:
     the unit tests of bstr, byteorder, crc32fast and regex-automata, which need
     `quickcheck`; what needs `pretty_assertions`, `matches` and others;
     `include_bytes!`; and the integration tests of regex and regex-automata,
     which need `serde`'s derive, a procedural macro.
  4. (done, for x86-64) `#[target_feature]`, `core::arch`,
     `repr(packed)`.  `memchr` and `aho-corasick`, each with a program that
     compares its searches with plain loops, print what they do with rustc at
     every level.  With 1.49's library, or the stand-in, `core::arch` has the
     integer functions that those two use and their like, not all.  Missing: a
     `__m256i` by value in an `extern "C"` function, which is refused.  Differs from rustc:
     - A reference to a field of a generic packed type (`&self.t` of a `G<T>`) is
       E0793 only where a `T` makes it unaligned, not at the definition, and a
       derive on a generic packed type does not ask for `T: Copy` (E0507).
     - `impl Copy` for a generic type is not checked for its fields (E0204) or a
       destructor (E0184).
     - A packed type that has a `repr(align)` one in it is accepted, as by
       rustc 1.101.
     - A constant that an instruction does not have (E0080) is an error in a
       function that is never called too.
     - If `retain`'s predicate panics, the vector is left empty; this can be seen
       only once panics unwind.
     - `core::panic::UnwindSafe` and `std::panic::UnwindSafe` are two traits.
  5. `async`, `gen`, `async gen`, `#[coroutine]`, async closures and `for await`
     are done.  A coroutine is a type like a closure's (`ClosureType::coroutine`);
     its body is built as one function with a `suspend` where it stops, and
     `vir::coroutine_split()` (SPEC-vir.md 8.9) finds what it keeps, so its size is
     known when its body is lowered: `Program::lay_out_coroutine()`.  Open:
     - It is often larger than rustc's: a variable that was moved from has its
       bytes still, and so has one whose address a call was given.
     - `#![feature(async_drop)]`: an async body waits for the destructors of
       what it drops, by rustc's rules (not in a `Box`, an assignment or an
       unwinding), and a future can end in the middle of one.  The body of
       `async_drop_in_place::<T>()` is made in the lowering (`drop_in_place`,
       `lower-coroutines.cpp`).  rustc crashes, drops an element twice or
       leaks in some of the programs of `run/async-drop-unfinished.rs`.  Its
       `async-drop-initial.rs` asks for the sizes of its futures, of which four
       are 32 bytes smaller here.
     - An assignment that nothing reaches to a variable without `mut` is an
       error.
  6. What `#[cfg]` or `#[test]` leaves out is skipped token by token
     (`configure.cpp`), so a syntax error in it is not found; rustc parses it
     first.  Open.
  7. `--extern`, `--edition` and the lint options are accepted, and ignored,
     where no input is a Rust file.  Open.
  8. (done, x86-64) ripgrep 14.1.1 with the 31 crates it needs, compiled in one run
     with 1.101's library.  `tests/tests.rs`, built by cargo, passes all 299 with our `rg`
     at `-O0` and at `-O2`, as it does with cargo's; 13 searches over `src/` print the
     same (by hand).  The crates' `cfg`s were taken from cargo's build, whose build
     scripts we do not run.  Not done: the unit tests of its own crates (`globset`,
     `grep-*`, `ignore`), arm64, and times against rustc's `-O`.
     Then cargo 0.102.0 (1.101's) with the 285 crates it is made of, 12 of them of
     procedural macros, in one run: 327 s and 10.7 GB at `-O0`, one core.  Each of the
     crates also compiles alone, all its functions checked.  The cargo that is made
     fetches, builds and runs packages; 36 commands of it give what the one built by
     rustc gives (the order of two jobs' lines aside).  Of cargo's own 4479 tests
     (built by rustc, they run the cargo they are given) it passes 3837, fails 267 and
     ignores 375: the same ones as the cargo that rustc builds; nearly all that fail
     want files that the published source does not have.  The C code that it needs
     (`libgit2`, `curl`, OpenSSL, SQLite) is cargo's build's.
     Then the own tests of the 25 crates that crates.io counts the most downloads of,
     with what those tests need (`rstest`, `quickcheck`, `rand` and others), at `-O0` and
     `-O2` by hand: of 87 test programs 83 say what rustc's do.  `base64`'s library
     tests take longer than the 300 s they were given: tried in parts at `-O2`
     they need 3 to 14 times rustc's time at its `-O3`, which is not looked into yet.
     `memchr`'s do that at `-O0` only.  `thiserror-impl`'s and `serde_derive`'s own run, but
     rustc's did not start here, so nothing is compared.  `syn`'s cannot be built from
     crates.io, with rustc either, and `windows-sys` has none on Linux.
  9. Impls for types that differ in a `for<'a>` only (`fn(&u8)` and
     `fn(&'static u8)`, `dyn Fn(A)` and `dyn Fn(&A)`) do not overlap: the lint
     `coherence_leak_check` says so, as rustc's (`Program::differ_in_binders`).
     Open: a Type has no lifetimes, so where nothing but the `for<'a>` says which
     of the two is meant, the use is refused as not supported; nor does
     `TypeId::of` tell such types apart.
  10. rustc's run-pass tests that compiled and then misbehaved are being worked
     through.  Open: an array whose parts an arm moves is dropped last part first
     also where that arm does not come back (`drop/if-let-guards.rs`).  A value of more than
     64 bytes is copied less: a parameter is used where it was passed, a moved
     argument is passed from where it is, and a slot is used again when the scope of
     its value has ended (`FunctionLowering::Room`), at every level.  A match arm
     with a guard keeps its slots: it may be made more than once.

## Tests

`vtest rust-run -O N` (`src/test/rust/run`): programs with their output and
exit status, at every level with VIR's verifier on.  `vtest rust-fail`
(`src/test/rust/fail`): diagnostics.  `vtest rust-depfile`: `-MD`,
`-Zlibrary-image` and `-Zlibrary-object`.  Where
`work/rust-src` exists, `rust-core-O0` and `-O2` run the same programs with
core's own files, and those marked `rust-run-needs: std` if `vendor/` is
there (`newer std`: 1.101's; `newer`: 1.101's or none); CI does not fetch them.  The expected output of every
program was compared once, by hand, with rustc 1.101 nightly's; the tests run
no other compiler.  `vtest rust-macros --vflags --sysroot=DIR`
(`src/test/rust/macros`): a crate of procedural macros and what uses it, with 1.101's
library only.
