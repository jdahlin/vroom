# Known problems and reporting bugs

vroom is not released yet. What does not work is listed where it belongs:

- [Platforms](platforms.md): what each target lacks.
- [Language standards](language-standards.md): features that are refused.
- [How far options are supported](option-support.md): options that do nothing, or only a part.
- [Issues labelled `bug`](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3Abug): known defects, wrong code among them.

## Reporting a bug

Open an [issue](https://github.com/jdahlin/vroom/issues/new) with:

1. The whole command line, and what `v++ --version` prints.
2. The source. For a file with many headers, add what `v++ -E` writes for the same command.
3. What happened, and what you expected. If clang behaves differently, say how.

A program that compiles and then gives a wrong result is the most serious kind. Say at which `-O` levels it happens.
