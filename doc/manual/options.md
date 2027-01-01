# Command-line options

`v++` takes the same options as clang. This page lists them by what you want to do, and each one links to a page with an example.

Not every option does all that it does in clang. Its page says so where that's the case. [How far options are supported](option-support.md) has a short overview, and [Options without effect](options/not-implemented.md) lists those that do nothing yet.

## Choose what to produce

Without any of these, `v++` compiles, links, and writes a program called `a.out`.

| Option | Result |
| --- | --- |
| [`-c`](options/object-file.md) | an object file, without linking |
| [`-S`](options/assembly.md) | assembly code |
| [`-E`](options/preprocess.md) | the source after preprocessing |
| [`-fsyntax-only`](options/syntax-only.md) | only messages, and no file |
| [`-o FILE`](options/output-file.md) | the output goes to `FILE` |
| [`-x LANGUAGE`](options/input-language.md) | reads the files after it as `LANGUAGE`, such as `c` or `c++` |
| [`-v`, `-###`](options/show-steps.md) | shows the steps, with or without running them |
| [`--version`, `-print-...`](options/compiler-information.md) | facts about the compiler |
| [`@FILE`](options/response-file.md) | reads more options from `FILE` |

## Choose the language

| Option | Effect |
| --- | --- |
| [`-std=STANDARD`](options/language-standard.md) | chooses the edition of C or C++ |
| [`-fno-exceptions`](options/exceptions.md) | turns off C++ exceptions |
| [`-fno-rtti`](options/rtti.md) | turns off run-time type information |
| [`--precompile`, `-fmodule-file=...`](options/modules.md) | compiles and finds C++ modules |
| [`-fsigned-char`, `-funsigned-char`](options/signed-char.md) | makes plain `char` signed or unsigned |
| [`-fshort-enums`, `-fpack-struct`](options/type-layout.md) | makes types smaller |
| [`-fms-extensions`](options/ms-extensions.md) | accepts Microsoft's extensions |
| [`-ffreestanding`](options/freestanding.md) | compiles for a system that may have no C library |
| [`-fno-builtin`](options/builtin.md) | treats functions such as `memcpy` as ordinary functions |
| [`-fno-threadsafe-statics`](options/threadsafe-statics.md) | leaves out the lock around local static variables |
| [`-fno-elide-constructors`](options/elide-constructors.md) | copies objects that a function returns |
| [`-fno-access-control`](options/access-control.md) | ignores `private` and `protected` |
| [`-fno-char8_t`](options/char8.md) | makes `u8"text"` of `char`, as before C++20 |
| [`-fno-operator-names`](options/operator-names.md) | makes `and`, `or`, and `not` ordinary names |
| [`-fno-aligned-new`](options/aligned-new.md) | `new` ignores large alignments |
| [`-fno-sized-deallocation`](options/sized-deallocation.md) | `delete` doesn't pass the size |
| [`-fcheck-new`](options/check-new.md) | `new` checks whether it got memory |
| [`-fno-use-cxa-atexit`](options/use-cxa-atexit.md) | destroys global objects by way of `atexit` |
| [`-ftemplate-depth=N`, `-fconstexpr-steps=N`](options/template-limits.md) | limits the work done while compiling |
| [`-fcheck-uninstantiated-templates`](options/uninstantiated-templates.md) | checks templates that nothing uses |
| [`-fstrict-flex-arrays=N`](options/flexible-arrays.md) | says which arrays can be longer than they look |
| [`-flax-vector-conversions=KIND`](options/vector-conversions.md) | says which vector types convert to each other |
| [`-trigraphs`](options/trigraphs.md) | accepts `??(` for `[` and the like |
| [`-fgnu89-inline`](options/gnu89-inline.md) | gives `inline` its old meaning in C |
| [`--edition=YEAR`, `--test`, and others](options/rust.md) | compiles Rust |

## Control warnings and messages

| Option | Effect |
| --- | --- |
| [`-WNAME`, `-Wno-NAME`](warnings.md) | turns a warning on or off |
| [`-Werror`](options/werror.md) | turns warnings into errors |
| [`-w`](options/no-warnings.md) | turns off all warnings |
| [`-pedantic`](options/pedantic.md) | warns about extensions |
| [`-Wframe-larger-than=BYTES`](options/frame-size.md) | warns about functions that use much of the stack |
| [`-Qunused-arguments`](options/unused-arguments.md) | keeps quiet about options without effect |
| [`-ferror-limit=N`](options/error-limit.md) | stops after `N` errors |
| [`--explain=ID`](options/explain.md) | explains a message |
| [`--fix`](options/fix.md) | applies suggested fixes to the source |
| [`-fdiagnostics-format=FORMAT`](options/message-format.md) | prints messages for programs to read |
| [`-fdiagnostics-style=STYLE`](options/message-style.md) | changes how messages look |
| [`-fdiagnostics-color=WHEN`](options/color.md) | says when to use color |
| [`-fno-spell-checking`](options/spelling-suggestions.md) | doesn't suggest names with a similar spelling |
| [`-fmacro-backtrace-limit=N`](options/macro-backtrace.md) | shows more or fewer steps for an error in a macro |
| [`-verify`](options/verify.md) | compares messages with comments in the source |

## Debug

| Option | Effect |
| --- | --- |
| [`-g`, `-gdwarf-VERSION`](options/debug-info.md) | adds debug information |
| [`-fmacro-prefix-map=OLD=NEW`](options/prefix-map.md) | changes paths that end up in the program |

## Optimize

| Option | Effect |
| --- | --- |
| [`-O0` to `-O3`, `-Os`, `-Oz`](options/optimization-level.md) | chooses between fast compiling and a fast program |
| [`-flto`](options/link-time-optimization.md) | optimizes across source files |
| [`-fwrapv`](options/wrapv.md) | makes signed integers wrap when they overflow |
| [`-fno-strict-aliasing`](options/strict-aliasing.md) | allows for code that reads an object through a pointer to another type |
| [`-ffast-math`](options/fast-math.md) | allows shortcuts in floating-point arithmetic |
| [`-ffp-contract=HOW`](options/fp-contract.md) | says whether `a * b + c` can be one operation |
| [`-ffp-model=MODEL`](options/fp-model.md) | sets the floating-point options together |
| [`-frounding-math`, `-ftrapping-math`](options/fp-environment.md) | allows for code that changes rounding or looks at errors |
| [`-fno-math-errno`](options/math-errno.md) | lets `sqrt` and others skip `errno` |
| [`-fno-inline`](options/inlining.md) | keeps functions apart |
| [`-fno-vectorize`](options/vectorize.md) | handles one loop element at a time |
| [`-fno-unroll-loops`](options/unroll-loops.md) | does one round of a loop at a time |
| [`-fno-optimize-sibling-calls`](options/sibling-calls.md) | keeps calls at the end of a function |
| [`-fno-jump-tables`](options/jump-tables.md) | uses comparisons for `switch` |
| [`-fno-finite-loops`](options/finite-loops.md) | keeps loops that have no effect |
| [`-fno-delete-null-pointer-checks`](options/null-pointer-checks.md) | keeps checks for null that seem unnecessary |
| [`-fno-omit-frame-pointer`](options/frame-pointer.md) | keeps the frame pointer for profilers |

Each of these turns off one step of the optimizer, which helps when you look for the reason that a program goes wrong:

| Option | Effect |
| --- | --- |
| [`-fno-rotate-loops`](options/rotate-loops.md) | a loop's test stays at the top |
| [`-fno-reorder-blocks`](options/reorder-blocks.md) | code stays in the order in which you wrote it |
| [`-fno-shrink-wrap`](options/shrink-wrap.md) | registers are saved at the start of a function |
| [`-fno-hoist-loop-constants`](options/hoist-loop-constants.md) | constants are loaded inside a loop |
| [`-fno-hoist-loop-values`](options/hoist-loop-values.md) | a loop computes the same value in every round |
| [`-fno-hoist-loop-addresses`](options/hoist-loop-addresses.md) | a loop computes the same address in every round |
| [`-fno-hoist-loop-loads`](options/hoist-loop-loads.md) | a loop reads the same value in every round |
| [`-fno-sink-increments`](options/sink-increments.md) | `p++` is computed before the last use of the old `p` |
| [`-fno-address-clone`](options/address-clone.md) | accesses share one address |
| [`-fno-carry-flags`](options/carry-flags.md) | overflow is found by comparing |
| [`-fno-redundant-extensions`](options/redundant-extensions.md) | keeps conversions that change nothing |
| [`-fno-sorted-tables`](options/sorted-tables.md) | a loop over a sorted table stays a loop |

## Add checks to the program

| Option | Effect |
| --- | --- |
| [`-fstack-protector`](options/stack-protector.md) | stops the program when an array on the stack overflows |
| [`-fcf-protection=branch`](options/cf-protection.md) | checks indirect jumps on x86-64 |
| [`-ftrivial-auto-var-init=zero`](options/auto-var-init.md) | sets variables without a value to zero |
| [`-fsanitize=array-bounds`](options/sanitize.md) | checks array indexes |

## Find headers and define macros

| Option | Effect |
| --- | --- |
| [`-D NAME=VALUE`, `-U NAME`](options/define.md) | defines or removes a macro |
| [`-I DIR`, `-isystem DIR`](options/include-directories.md) | looks for headers in `DIR` |
| [`-include FILE`](options/include-file.md) | reads `FILE` before the source |
| [`-MD`, `-MMD`, `-MF FILE`](options/dependencies.md) | lists the headers a file uses, for `make` or Ninja |
| [`-H`](options/list-headers.md) | prints each header as `v++` opens it |
| [`-emit-pch`, `-include-pch FILE`](options/precompiled-header.md) | makes and uses a precompiled header |
| [`-nostdinc`](options/no-standard-headers.md) | leaves out the standard places |
| [`-MJ FILE`](options/compile-commands.md) | writes an entry for `compile_commands.json` |

## Link

| Option | Effect |
| --- | --- |
| [`-l NAME`, `-L DIR`](options/libraries.md) | links a library, and says where to look for it |
| [`-shared`](options/shared-library.md) | makes a shared library |
| [`-static`](options/static.md) | puts all libraries in the program |
| [`-pie`, `-no-pie`](options/pie.md) | loads the program at any address, or at a fixed one |
| [`-Wl,OPTION,...`](options/linker-options.md) | passes options to the linker |
| [`-stdlib=LIBRARY`](options/cxx-library.md) | chooses the C++ library |
| [`-pthread`](options/pthread.md) | compiles and links a program that uses threads |
| [`-nostdlib`](options/nostdlib.md) | leaves out the system's libraries |
| [`-framework NAME`, `-dynamiclib`](options/macos-linking.md) | links for macOS |

## Control the generated code

| Option | Effect |
| --- | --- |
| [`-fPIC`](options/position-independent-code.md) | makes code that can go in a shared library |
| [`-fvisibility=KIND`](options/visibility.md) | sets which symbols a shared library shows |
| [`-fno-semantic-interposition`](options/semantic-interposition.md) | lets a shared library call its own functions directly |
| [`-fdirect-access-external-data`](options/direct-access-external-data.md) | lets a program use other files' variables directly |
| [`-ftls-model=MODEL`](options/tls-model.md) | sets how the program finds thread-local variables |
| [`-ffunction-sections`](options/sections.md) | lets the linker drop unused functions |
| [`-falign-functions=N`](options/align-functions.md) | sets where functions start |
| [`-finstrument-functions`](options/instrument-functions.md) | calls a function of yours at each entry and exit |
| [`-fpatchable-function-entry=N`](options/patchable-functions.md) | leaves room to patch functions |
| [`-Wa,OPTION`](options/assembler-options.md) | passes options to the assembler |

## Compile for another system or processor

| Option | Effect |
| --- | --- |
| [`--target=TRIPLE`](options/target.md) | compiles for another system |
| [`--sysroot=DIR`](options/sysroot.md) | looks for that system's headers and libraries in `DIR` |
| [`--gcc-install-dir=DIR`](options/gcc-toolchain.md) | chooses which GCC to take the C++ library from |
| [`-march=CPU`](options/march.md) | uses every instruction that `CPU` has |
| [`-mtune=CPU`](options/mtune.md) | prefers what's fast on `CPU` |
| [`-mFEATURE`, `-mno-FEATURE`](options/processor-features.md) | uses or avoids one processor feature, such as `avx2` |
| [`-mmacos-version-min=VERSION`](options/macos-version.md) | sets the oldest macOS |
| [`-mwindows`, `-municode`](options/windows-programs.md) | sets the kind of Windows program |
| [`-mexec-model=MODEL`](options/wasm-exec-model.md) | makes a WebAssembly program or library |

## Compile a kernel or firmware

| Option | Effect |
| --- | --- |
| [`-mgeneral-regs-only`](options/general-regs-only.md) | uses no vector or floating-point registers |
| [`-mno-red-zone`](options/red-zone.md) | leaves the space below the stack pointer alone |
| [`-mstrict-align`](options/strict-align.md) | makes no unaligned accesses on arm64 |
| [`-mcmodel=MODEL`](options/code-model.md) | sets how far apart code and data can be |
| [`-mfunction-return=HOW`](options/return-thunks.md) | sends returns through a function of the kernel's |
| [`-mstack-protector-guard=PLACE`](options/stack-protector-guard.md) | says where the stack protector's value is |
