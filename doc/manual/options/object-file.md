# Object file: `-c`

`-c` compiles each source file to an object file and stops there. You need it when a program has more than one source file, so that a change to one of them doesn't mean compiling all of them again.

```console
$ v++ -c main.cpp square.cpp
$ ls *.o
main.o  square.o
$ v++ main.o square.o -o program
```

The last command links the objects into a program. Use `v++` for that step too, because it adds the C++ library and the system's startup files.

The object is named after the source and goes in the current directory. To put it somewhere else, add [`-o`](output-file.md), with one source file at a time.
