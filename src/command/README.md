# command: the front ends of the library

A front end is one compiler's manners: its options, its defaults, its look of a
diagnostic.  It turns a command line into a `vroom::Invocation` and records into
text, and compiles, links and looks for nothing itself.

| Header (`include/command/`) | Purpose | State |
|---|---|---|
| `command.h` | what all share: `CommandLine`, `ParsedCommand`, `parse` by dialect | written |
| `clang.h` | `clang`, `clang++`, `gcc`, `g++` | stub |
| `msvc.h` | `cl` | stub |

A front end includes nothing of another.  `vbuild` is not one: it reads a build's
graph and parses the commands in it with these.
