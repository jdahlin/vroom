# Finding the toolchain

Status (2026-12-28): a plan, nothing written.  Steps TC0-TC9 at the end.

`src/vroom/` cannot prepare an ordinary command yet: `toolchain_find` is a stub that answers only
a command with `-nostdinc -nostdlib`.  This plan is the interface we want first, then the code
behind it, one system at a time.  The old driver is not touched.

## What it is for

A program is made of our output and of parts that are not ours: the C library's headers,
`crt1.o`, `libstdc++`, an SDK.  Three questions are asked about them, and they are kept apart:

| Question | Asked | Answer follows from |
|---|---|---|
| What is installed for this target? | once in a session | the target, the sysroot, the machine |
| Which directories does this source search? | per source | that answer, the language, `-nostdinc` and its like |
| What does this link get around its inputs? | per link | that answer, the kind of output, `-static-libgcc` and its like |

Only the first reads the disk.  The other two are functions of values.

## What is wrong today

In the old driver (`searchpath.cpp`, `link-linux.cpp`):
- Headers and link look for GCC separately, with different lists of triples and different
  conditions, so one command can use the headers of one GCC and the libraries of another.
- A version directory is tried as the whole numbers 30 to 4.  `14.2.1` is never found.
- An arm64 link searches `/lib/x86_64-linux-gnu`.
- What is missing is said without where it was looked for.
- Every command looks again.

In our own skeleton:
- `ToolchainRequest` mixes what to find with what to use, so `-static-libgcc` looks again, and
  `Session` has to work out what a command needs (`toolchain_needed`).
- `plan_make` gives every source the same system directories.  In `clang++ a.c b.cc` the C file
  would get the C++ library's.
- A missing part fails the lookup, also for a command that does not use it.
- An include directory cannot say that its headers are `extern "C"`, which line markers show.
- `target_triple_parse` drops `-musl`, so such a target would get glibc's paths.

## The interface

### In use

Most callers never see it:

```cpp
vroom::Session session({});
Result<PreparedCommand> prepared = session.prepare(std::move(invocation));
```

A tool that wants the answer itself (`-print-search-dirs`, `-v`, an editor):

```cpp
Files files({.directory = "/work"});
const Result<Toolchain> found = toolchain_find({.target = target}, files);
for (const SystemDirectory &directory : found.value.headers)
    show(directory);
for (const Candidate &candidate : found.value.candidates)
    explain(candidate); /* "/usr/lib/gcc/x86_64-linux-gnu/14: older than 15" */
```

The planner, once for each source and once for the link:

```cpp
job.system_directories = toolchain_headers(
    toolchain, header_use(invocation, *source), plan.storage);

Result<RuntimeInputs> around =
    toolchain_runtime(toolchain, invocation.link.runtime, invocation.link.kind);
```

A test, on any machine, of a system that it is not:

```cpp
Files fedora({.given = fedora_tree, .disk = false});
```

### What is installed: `vroom/toolchain.h`

```cpp
/* Where to look.  Nothing about what a command uses: requests that are equal
   have one answer in a session */
struct ToolchainRequest {
    Target target;
    std::string_view sysroot;            /* empty: the target's usual place */
    std::string_view resource_directory; /* our own headers and runtime */
    std::string_view gcc_directory;      /* this GCC; empty: the newest */
    WindowsPlaces windows;               /* what the registry said */
};

/* Whose a header directory is, so that a command can do without */
enum class HeaderOwner : uint8_t { Compiler, CLibrary, Libstdcxx, Libcxx };

struct SystemDirectory {
    HeaderOwner owner;
    IncludeDirectory directory;
};

/* A place that was looked at, and what came of it.  -v and the errors are made
   of these, so they cannot say anything else than what was done */
enum class Verdict : uint8_t { Used, Older, Incomplete, Absent };
struct Candidate {
    ToolchainPart part;
    Verdict verdict;
    std::string_view path;
    std::string_view lacks; /* of Incomplete: "crtbegin.o" */
};

/* What is installed, whether or not a command uses it.  A part that is not
   there is empty, and `candidates` has where it was looked for.  Owns its
   strings; not changed once made, so any number of threads read it */
struct Toolchain {
    Storage storage;
    /* all of them, in search order.  Leaving out what a source does not use
       gives its order too */
    common::Owned<common::vector<SystemDirectory>> headers;
    common::Owned<common::vector<std::string_view>> library_directories;
    std::string_view startup_directory;  /* crt1.o and its like */
    std::string_view compiler_directory; /* crtbegin.o, libgcc */
    std::string_view dynamic_linker;     /* its path when the program runs */
    common::Owned<common::vector<Candidate>> candidates;
    Dependencies dependencies;
};

/* Fails when the target is one we do not know, or a place is there and cannot
   be read.  A part that is not installed is no failure */
[[nodiscard]] Result<Toolchain> toolchain_find(const ToolchainRequest &request,
                                               Files &files);
```

### What a command uses of it

```cpp
/* Of one source: C has no C++ library, whatever the command's name is */
struct HeaderUse {
    bool compiler = true;  /* -nobuiltininc */
    bool c_library = true; /* -nostdinc (with the others) */
    CxxLibrary cxx_library = CxxLibrary::None;
};
[[nodiscard]] common::VspanRange<const IncludeDirectory>
toolchain_headers(const Toolchain &toolchain, const HeaderUse &use,
                  Storage &storage);

/* Of one link: a part of LinkOptions */
struct RuntimeUse {
    bool startup_files = true;
    bool default_libraries = true;
    CxxLibrary cxx_library = CxxLibrary::None;
    bool cxx_library_is_static = false;
    bool compiler_runtime_is_static = false;
    bool threads = false;
    bool wide_entry = false; /* Windows: the program starts at wmain */
};
struct RuntimeInputs {
    common::Owned<common::vector<LinkInput>> before, after;
};
/* Fails when a part that `use` asks for is not installed */
[[nodiscard]] Result<RuntimeInputs> toolchain_runtime(const Toolchain &toolchain,
                                                      const RuntimeUse &use,
                                                      LinkOutput output);

/* "no GCC installation was found; looked in ..."; empty: the part is there */
[[nodiscard]] std::string_view
toolchain_missing(const Toolchain &toolchain, ToolchainPart part,
                  Storage &storage);
```

`toolchain_headers` cannot fail: a C++ file that includes nothing compiles without a C++ library.
When `<vector>` is not found, `toolchain_missing` is the note under that error.  A link has no
such later moment, so there it is the error.

### Reading the machine: `vroom/files.h`

`Files` stays the only way to read.  It gets what a lookup asks:

```cpp
struct FileSource {
    std::string_view directory;
    common::VspanRange<const GivenFile> given;
    bool disk = true; /* false: there are only the given ones */
};

/* whether there is such a file or directory */
[[nodiscard]] bool exists(std::string_view path);
/* the names in a directory, sorted; none if there is no such directory */
[[nodiscard]] common::VspanRange<const std::string_view>
names(std::string_view directory);
```

`Dependencies` gets the paths that existed and the directories that were listed, with a digest of
the names.  Installing GCC 16 then changes the answer without changing a file that was read.

The registry is no file.  `windows_places_find(Storage &)` reads it, through `port/`, and a front
end puts the answer in the request, as it does with `SDKROOT`.

### Inside: one file for each system

`Search` is private to the module.  It joins the sysroot, asks `Files`, and writes a `Candidate`
for every place, so a finder cannot forget to:

```cpp
static void linux_find(const ToolchainRequest &request, Search &search,
                       Toolchain &found)
{
    const LinuxLayout &layout = linux_layout(request.target);
    const std::string_view gcc =
        search.newest(ToolchainPart::Gcc, layout.gcc_directories, "crtbegin.o");
    if (!gcc.empty()) {
        found.compiler_directory = gcc;
        search.headers_add(HeaderOwner::Libstdcxx, libstdcxx_paths(gcc, layout));
    }
    search.headers_add(HeaderOwner::Libcxx, {"/usr/include/c++/v1"});
    search.headers_add(HeaderOwner::Compiler, own_headers(request));
    search.headers_add(HeaderOwner::CLibrary, layout.c_headers);
    found.startup_directory = search.first(ToolchainPart::StartupFiles,
                                           layout.library_directories, "crt1.o");
    found.dynamic_linker = layout.dynamic_linker;
}
```

`LinuxLayout` is a constexpr table: one row for each architecture and C library, with the triples,
the multiarch name and the dynamic linker.  A distribution that puts things elsewhere is another
entry in a row, not code.

| File in `src/vroom/` | Has |
|---|---|
| `toolchain.cpp` | `toolchain_find`'s switch over the systems, `toolchain_headers`, `toolchain_missing` |
| `toolchain-search.h`, `.cpp` | `Search`, and the order of versions (`9` < `13-posix` < `14.2.1`) |
| `toolchain-linux.cpp`, `-darwin`, `-windows`, `-wasm` | the layout, its finder, its runtime inputs |

## Choices to review

1. **A missing part is no failure of the lookup.**  It is one when a link uses it.  This is what
   lets all commands for a target share one toolchain.
2. **A command's given files do not change its toolchain.**  They are unsaved sources.  A made-up
   system is given to the session (`SessionOptions::system`, a `FileSource`), for all its commands.
   Today a command with given files gets a toolchain of its own.
3. **Everything is looked for at once,** also what no command has asked for.  A probe is cheap
   (below), and a lazy lookup would need a lock on each use.
4. **Paths are spelled as clang spells them** (`/usr/lib/gcc/x86_64-linux-gnu/15/../../../../include/c++/15`):
   depfiles and `-H` show them, and we compare those with clang's.
5. **Linux links use GCC's `crtbegin.o` and libgcc,** as clang does.  Using our own runtime is
   another change.
6. **Our own headers are what the resource directory has.**  `src/headers/x86/` lacks
   `immintrin.h` and the rest, so on x86-64 Linux the caller must still name a clang's directory
   for them.  Writing them is not this plan's.

## What it costs

Measured here with a warm cache: asking whether a path exists 0.17 µs, listing the GCC versions
1.2 µs.  `clang -###` on one C file asks for paths 269 times, 195 of them different.

Goals, for x86-64 Linux: at most 40 questions and 50 µs for a lookup, one lookup for a session, and
a kept command still at most 8.5 KB (8.0 today).  A cold disk is not measured.

## Tests

`vroom-toolchain-test`, a program like the other two.  A system is a list of paths, so each runs on
every host:
- Debian, Fedora, Arch, a Debian cross compiler, Alpine; macOS with the command line tools and with
  Xcode; Visual Studio with an SDK; Emscripten's sysroot.  What is expected of each comes once from
  `clang -###` on such a system and is checked in; no test runs clang.
- Two GCCs of which the newer lacks its C++ headers; a sysroot with nothing in it; and that the
  message says where was looked.
- That the number of questions stays below its limit.
- `--show TARGET` prints what this machine has, to compare by hand with clang and the old driver.

## Steps

Each is a commit to review on its own.

| Step | What | Done when |
|---|---|---|
| TC0 | The headers above, with stubs; the planner asks per source and per link; `toolchain_needed` goes | the present tests pass, and a C file beside a C++ file gets no C++ directory |
| TC1 | `Files`: the disk, `exists`, `names`, `disk = false` | tests with a given tree and with a real directory |
| TC2 | Linux with glibc, x86-64 and arm64: headers | the lists are clang's for each Linux tree |
| TC3 | The same: startup files and libraries, for each kind of output | the link inputs are clang's; `vroom-scheduler-test` runs ordinary commands, and is measured |
| TC4 | musl: `Target` says which C library | Alpine's tree, and the musl CI job |
| TC5 | `-print-search-dirs`, `-v`'s part, the notes for what is missing | the answers are clang's |
| TC6 | macOS | the macOS trees, and `--show` on the CI machine |
| TC7 | Windows with MSVC: the registry, the newest toolset and SDK | the Visual Studio tree, and the Windows CI job |
| TC8 | WebAssembly: Emscripten and WASI | their trees |
| TC9 | MinGW-w64 | its tree; last, since its CI jobs are off |

After TC3 the lookup is real for the systems we build on most, and `Session::compile` can be the
next part.  To find out in TC2: which GCC clang 23 takes when the newest has no C++ headers.

## Not in this plan

- Merging the command's `-I` with these directories (a system directory named by `-I` stays where
  the system's is): the preprocessor's part of a compile job.
- Keeping the answer from one run of `vbuild` to the next.  `dependencies` has what that needs.
- Downloading or installing a toolchain.
