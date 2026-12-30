# Options without effect: `-Qunused-arguments`

`v++` warns when you pass an option that it knows but doesn't implement:

```console
$ v++ -ftrapv -c total.cpp
v++: warning: -ftrapv is not implemented yet: signed overflow does not trap [-Wunused-command-line-argument]
```

Read these before you silence them, because the warning tells you what you don't get. If you've decided that you can live without it, `-Qunused-arguments` turns off all of them.

To silence only some, put the options between these two:

```sh
v++ --start-no-unused-arguments -ftrapv --end-no-unused-arguments -c total.cpp
```

A misspelled option is an error, and these don't change that.
