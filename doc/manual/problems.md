# Known problems and reporting bugs

vroom hasn't been released yet, and there are gaps. Before you spend time on a strange error, see if it's one of the known ones:

- [Platforms](platforms.md) says what's missing on each system.
- [Language standards](language-standards.md) lists the C++ features that don't work.
- [How far options are supported](option-support.md) lists options that do nothing, or only part of what they do in clang.
- [Issues labeled `bug`](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3Abug) are the defects reported so far.

## Report a bug

Open an [issue](https://github.com/jdahlin/vroom/issues/new) and include:

1. The full command, and what `v++ --version` prints.
2. The source. If it includes many headers, run the same command with `-E` and attach the output, which has all of them in one file.
3. What happened, and what you expected. If clang does something else, say what.

The worst kind of bug is a program that builds and then gives the wrong answer. If you find one, try it with `-O0`, `-O1`, and `-O2`, and say which of them go wrong.
