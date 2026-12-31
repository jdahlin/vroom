# Rules for the code

These rules hold for all code in `src/`. Most of them are checked by `vtest --check all`, which also runs when you commit. [`STYLE.md`](https://github.com/jdahlin/vroom/blob/main/doc/STYLE.md) has the details, and the rules for names and comments.

## Where code goes

- Code for one processor is in `arch/CPU/`, and code for one target system in `platform/SYSTEM/`.
- Code for the computer that the compiler runs on is in `port/`. Nothing else opens files or starts threads.
- A module uses only the modules below it. The parser never includes the analysis.
- A component is a C++ module, `DIR/NAME.cppm`. `common/` and `port/` are still headers.
- A header that several modules use is in `include/`, at the module's path. Other headers stay beside their files.

## Memory and containers

The compiler uses no container, string, stream, or smart pointer from the C++ library, because they allocate memory one piece at a time. `include/common/` has replacements:

| You need | Use |
| --- | --- |
| An array that grows | `vector` in `vector.h` |
| A map or a set | `unordered_map` and `unordered_set` in `hash-table.h` |
| Text or bytes that grow | `Buffer` in `buffer.h` |
| Memory that's freed all at once | `BlockArena` in `block-arena.h`, or `Region` in `region.h` |
| A hash of some bytes | `hash.h` |
| Loading, storing, and aligning bytes | `bytes.h` |

If one of them lacks something, add it there instead of writing a second one.

Headers such as `<algorithm>`, `<array>`, and `<string_view>` never allocate, so you can use them. `vtest --check std-headers` has the list.

## Speed

Measure before and after a change that's about speed, and put the numbers in the pull request. An optimization of the compiler itself needs a measurement too.

## Errors and options

- What the compiler can't handle has to be an error that says why. There's no second way to compile the same thing.
- A new switch is a command-line option. The code reads no new environment variables.
- Output for developers is an option too: `-fcxx-dump=WHAT` for C++, and `-fvir-*` for VIR.

## Text from the standards

You can cite the C++ standard and the ABI, and quote a sentence exactly. Their licenses don't allow copying more than that into the repository.
