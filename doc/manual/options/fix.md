# Apply fixes: `--fix`

`--fix` changes your source file where a message comes with a fix that's sure to be right.

```console
$ v++ -x c --fix -c total.c
total.c:2:18: error: expected ';' at end of declaration
total.c: note: applied 1 fix-it
1 error generated.
```

The missing semicolon is now in the file. The command still fails, because the error was there when it ran. Run it again to see whether anything is left.

Commit or save your work first, so that you can look at the difference. If you'd like to see the change without making it, use `-fdiagnostics-generate-patch`, which prints it as a patch.

C++ messages don't carry fixes yet, so the option does nothing for them.
