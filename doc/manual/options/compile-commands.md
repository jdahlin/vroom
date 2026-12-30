# `compile_commands.json`: `-MJ`

Editors and tools such as clangd read a file called `compile_commands.json` to find out how each source file is compiled. `-MJ FILE` writes the entry for one file while compiling it.

```sh
v++ -MJ main.o.json -c main.cpp
```

Each entry ends in a comma. When all files are done, join them and add the brackets:

```sh
(echo '['; cat *.o.json | sed '$ s/,$//'; echo ']') > compile_commands.json
```

If you use CMake, set `CMAKE_EXPORT_COMPILE_COMMANDS` to `ON` instead, and it writes the whole file.
