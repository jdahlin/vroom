# Header dependencies: `-MD`

A build tool has to know which headers a file includes, so that it can compile the file again when one of them changes. `-MD` writes that list while it compiles:

```console
$ v++ -MMD -MP -c main.cpp -o main.o
$ cat main.d
main.o: main.cpp config.h
config.h:
```

In a makefile, you use it like this:

```make
%.o: %.cpp
	v++ -MMD -MP -c $< -o $@

-include $(wildcard *.d)
```

CMake and Ninja do all of this for you.

| Option | Effect |
| --- | --- |
| `-MD` | writes the list next to the object, with system headers |
| `-MMD` | the same without system headers |
| `-MF FILE` | writes the list to `FILE` |
| `-MP` | adds an empty rule per header, so that `make` doesn't fail when you delete one |
| `-MT NAME` | changes the name before the colon |
| `-MQ NAME` | the same, and protects characters that `make` treats specially |
| `-M`, `-MM` | prints the list and compiles nothing |
| `-MG` | with `-M` or `-MM`, lists headers that don't exist yet, for those that the build generates |
