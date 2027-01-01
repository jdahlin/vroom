# vroom: the toolchain as a library

Compile, link and archive by typed requests instead of command lines.  What is
not written answers `Status::Unimplemented`.  `vcc` and `v++` (`bin/v++/`) and `vtest` are
clang's command line on it, which `vbuild` runs its compiles by; `vlink` uses it for the objects of
`-flto` alone, and `vbuild`'s links do not go through it yet.

```
command/            words -> Invocation, diagnostics -> text
   |
vroom/   Session::prepare (toolchain_find, plan_make) -> compile, link, archive
   |                                    (or an Executor: many at once)
frontend/ codegen/ as/ ld/
```

| Header (`include/vroom/`) | Purpose | Boundary | State |
|---|---|---|---|
| `invocation.h` | one command, understood | no argv, no spelling of an option | types |
| `options.h` | the vocabulary of a compile | says what is wanted, not who asked | defaults of code generation written |
| `inspection.h` | what vroom's own developers ask a compile to show | nothing a user needs | written; the preprocessor's token checks are left |
| `link.h` | the vocabulary of a link: the linkers' own, and what a link takes from the toolchain | one ordered input list | types |
| `files.h` | the only way to read a file | knows no include path | written |
| `toolchain.h` | finds headers, startup files, libraries; says which a source or a link gets | the only place that looks; reads no environment | written |
| `plan.h` | cuts an invocation into jobs | decides, does nothing | written |
| `session.h` | runs jobs, holds what they share | nothing in it changes a result | written |
| `staged-link.h` | a link that is given its objects as they are compiled | their order changes nothing | written; the work is still all in `finish` |
| `stop.h` | asks running work to end | an argument of a call, never in a job | written |
| `header-boundary.h` | a C++ compile stops behind its `-include` files, and another source goes on from there (`vbuild --share-headers`) | the stop alone; who may share is the caller's | written |
| `header-image.h` | vroom's C++ library analysed once and kept in a file (`-fstd-image`) | the same object and messages as without; else the command begins again | written |
| `executor.h` | many compiles of a session at once | knows no graph or priority | written |
| `precompiled-header.h` (here) | `-emit-pch`, `-include-pch`: how to come to a header again | saves no analysis | written |
| `kept.h` | a list of values that own something | add and look | written |
| `host-processor.h` | the machine's own processor, for a front end's "native" | a target never follows from it by itself | written |
| `result.h` | what a job gives back | facts; what to do is the caller's | types |
| `diagnostic.h` | messages as records | no stream, no style | written |
| `serialize.h` | the keys of a job and a toolchain | the request, not its files' contents | written |
| `link-time.h` | compiles the units that a link meets (`-flto`, [PLAN-lto](../../doc/PLAN-lto.md)) | a link of the library has it by itself | written, for ELF |
| `storage.h` | the memory behind a returned value | not a job's working memory | written |

`job-fields.h` (here) names every field of a compile job and what follows from it;
a new field that is not in it does not compile.

Where a system's parts are is one file for each: `toolchain-linux.cpp`, `-darwin`, `-msvc`,
`-mingw`, `-wasm`.  `toolchain-search.h` has what they share, `toolchain-gcc.h` a GCC installation.
A distribution that puts things elsewhere is a table entry there, not code.

Rules:

- Nothing here includes `command/` (`vtest --check layering`).
- No `getenv`, no `getcwd`, no clock, no stream, no `exit`: input comes in the request, output goes out
  in the result.
- Raw choices and made choices are different types (`CodegenRequest`,
  `CodegenOptions`); one function goes between them.
- A stub calls `unimplemented()`, so `grep -rn unimplemented src/vroom src/command`
  is the list of what is left.

## Who keeps what alive

A job points into its invocation, toolchain and plan.  A `PreparedCommand` holds the first and
the last, and the session the toolchains, one for all commands that ask for the same.  So who
has a scheduler keeps the session and the `PreparedCommand`s (in a `Kept`) until the jobs are
done.  A result owns all it has.

What jobs share (files read, macros, names) is the process's, not a session's: a second session is as
warm as the first, and an internal error that breaks it breaks it for both (`Session::usable`).  It
grows with the files that are read, never with the compiles: `pp::memory_kept()` measures it, and
`vroom-compile-test` holds it still.

`src/test/vroom/scheduler-test.cpp` is a small build made of these parts: read it to see how they
are used.  `vroom-scheduler-test --measure N` says what N kept commands cost.

## How a job is compiled

`compile.cpp` has the stages; each other file here does one thing for it:

| File | Purpose |
|---|---|
| `compile-target` | the target's processor and features, looked up once |
| `predefined-macros` | clang's macros for the job's choices |
| `compile-options`, `generator-options` | the job in the options of the preprocessor, front ends and code generator; all typed, none is written as a word (C++: `cplusplus::FrontEndOptions`; warnings: `diag::WarningChoice`, which everyone shares) |
| `diagnostic-collect` | the engine's records, and what the other layers give to a `common::MessageSink`, as `Diagnostics` |
| `depfile` | make's rule |
| `forgotten-headers` | the standard headers of names that were not found; `compile` tells them |
| `image-run` | a compile by an image of the C++ library (`header-image.h`): made, mapped, or given up and begun again |
| `unit-watch` | the rules that say whether a unit behind shared headers is the one that is compiled alone (vbuild's, and the image's) |
| `output-files` | all files of a job, or none |
| `job-boundary` | where a layer that gives up lands, and its last words; the link's too |
| `scratch-file` | a file for a layer that can only write to one |

- The layers give up by a jump, which runs no destructor.  `job_guarded()` is the one place it lands;
  what a stage must give back is in `Compile`, outside of it.
- No message is read back from text.  A layer without a diagnostic engine (the assembler, Rust's front
  end, the linkers) gives each to a sink (`common/message.h`); what it says when it gives up is kept
  without taking memory.
- Assembly, and what developers ask to see (`inspection.h`), still come by a scratch file.  An ordinary
  compile or link opens none.
- A failure is `Failed` when the program is wrong, `SystemFailed` for a limit, no memory or a file
  that cannot be read or written, `InternalError` for a bug of ours.  The session ends only if that
  bug was met with a lock held.
- `vroom-compile-test` runs the same command lines through `driver/` and through here and compares the
  bytes: object, assembly, text, macros and depfile, for ten targets.  Where they differ on purpose the
  command says clang's default: `driver/` has math-errno on musl, no stack protector on macOS, and for
  MSVC a frame pointer and no `-fwrapv`.
  `vroom-compile-test --command DIR clang++ -O2 -c @path/x.cc -o made.o` compares one real command.

What a compile does not do yet, and says (`unimplemented()`):

- take the contents of an included file from the caller; compare, hash or count tokens; `-E` of Rust.

... and does not say:

- `__DATE__` and `__TIME__` are in UTC; clang uses local time unless `SOURCE_DATE_EPOCH` is set.
- `SDKSettings.json`, which clang reads for macOS, is not in the depfile.
- A `StopFlag` is looked at between the stages, not in them.

## How a job is linked

The four linkers (ELF in `ld/`, Mach-O, PE and WebAssembly in `platform/`) take a `LinkRequest`
(`ld/link-options.h`): the vocabulary of `vroom/link.h` is theirs, so no option is said twice and
none is written as a word.  `link.cpp` fills one from the job, refuses what the format's linker cannot
do (`missing_of()`), and calls `ld::link`.  The linkers' command lines are vlink's.

- Two things go beside the request, in `ld/link-host.h`: inputs whose bytes are in memory, by name, and
  a call for each file the linker reads or looks for in vain.  From it come the result's dependencies.
- An object from memory keeps its name in messages; a second one of the same name is `unit.c (2)`.
- A linker's text becomes records: a line `PROGRAM: error: ...` starts one, the lines below it
  (`>>> referenced by ...`) are its notes.
- The output is the linker's to write: the ELF one replaces the file at the end, PE and WebAssembly write
  it in place.
- ELF links of one process run one at a time, and PE links too: those linkers keep state of the process.
- `vroom-link-test` gives the same options as words to `ld::ld_main` and typed to the library, and compares file and
  messages: `vlink-opts`' cases, then a small program for each other format, from disk and from memory.
  `vroom-link-test --command DIR clang++ a.o -o b` runs one real command.

What a link does not do yet, and says (`unimplemented()`): `-u` for ELF and Mach-O; a static
position-independent program; `-z execstack`;
`-r` but for ELF; for macOS also `-e`, a map and whole archives.

... and does not say:

- For macOS, `-s` removes debug information alone.
- `libvcc.a` (Mach-O) and `vccrt.lib` (MSVC) are found beside the running program, which is not in the job.
- The `.tbd` files that another one re-exports are not among the dependencies.
- `--hash-style` changes nothing: vlink writes both tables.
- A `StopFlag` is looked at before the link, not in it.

## How an archive is made

`archive.cpp` lays it out and writes it; `object-symbols.cpp` reads which names a member defines (ELF,
Mach-O, COFF with its large objects and imports, WebAssembly).

- The bytes are those of `llvm-ar qcsD`, in GNU's, macOS' and Microsoft's format: no times, owners or
  modes.  It is always a new archive, and members of one name all stay, in the job's order.
- With no output named, the result has the bytes, which a link takes as a given file.
- A thin archive names its members from its own directory.
- A damaged object is an error; a file that is no object is a member without symbols.
- `vroom-archive-test` holds it to digests of llvm-ar's archives, cuts objects off at each byte, and links
  with what it made.  `--make FORMAT DIR OUT FILE...` makes one to compare by hand.

What it does not do yet, and says: 4 GiB or more; an archive in a thin one; symbols of LLVM's own objects
and of 32-bit ELF and Mach-O files.  Arm64EC's table of its own symbols is not written, nor said to be missing.

## How a toolchain is found

- What is not installed is no failure until a command uses it.  So all commands for a target share
  one toolchain, and a C file in a command with C++ files gets no C++ headers.
- A command's given files are its sources and change no toolchain.  A made-up system is the
  session's: `SessionOptions::system`.
- Everything is looked for at once: a question costs 0.2 µs, and a lazy lookup a lock on each use.
  Debian takes 37 questions and about 60 µs (`clang -###` asks 269 times).
- Paths are spelled as clang spells them, `.../gcc/x86_64-linux-gnu/15/../../../../include/c++/15`:
  depfiles show them.  A directory that is not there is left out, and remembered as absent.
- Not as clang: a GCC without C++ headers is passed over for an older one that has them, and
  Emscripten's `include/compat` is first.
- `vroom-toolchain-test` holds each system to clang's recorded answers
  (`src/test/vroom/toolchain-systems.h`).  `--show TARGET clang++ x.cc` prints what this machine has.

## Open

- The resource directory has no `immintrin.h` and the like, so a compile for x86-64 has to name a
  clang's directory with `-resource-dir`.
- A C library without its headers (Debian without `libc6-dev`) is not said to be missing when
  another directory of its kind is there; the link then says that `crt1.o` is.
- `-fms-runtime-lib` is not read: a link for MSVC takes the static C library, as clang's default.
- Keeping a toolchain from one run of `vbuild` to the next: its `dependencies` say when it is stale.

- Which defaults are the language's or the target's, and which are clang's manners: the resolvers
  have clang 23's for all.  An MSVC front end can say its own in the request.
- Resolved language options have the type of the unresolved ones; only code generation has two.
- Writing a depfile from a cached result: `FileRead` does not say which files are system headers,
  which `-MMD` leaves out.
- A link that waits for another command's object finds it by the path in its inputs, and `-lNAME`
  of a library that the build makes is not found so: the caller has to know.
- When a compile's bytes are wanted in memory, the caller clears `outputs.main` of its job.
- `Files::read` and the planner's check of output names search lists; to be measured when a build
  keeps many files in memory.
