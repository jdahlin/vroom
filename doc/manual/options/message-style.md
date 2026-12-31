# Look of messages: `-fdiagnostics-style` and others

`-fdiagnostics-style` chooses between three layouts:

- `vcc` is the default, and draws the source line with marks under it.
- `clang` copies clang's layout.
- `narrated` uses words instead of drawings, which works better with a screen reader.

Here's an error in the narrated style:

```console
$ v++ -x c -fdiagnostics-style=narrated -c total.c
total.c:2:18: error: expected ';' at end of declaration
  the source line is: int limit = 100
  fix: insert ';' at line 2, column 18
1 error generated.
```

You can also turn off single parts:

| Option | Leaves out |
| --- | --- |
| `-fno-caret-diagnostics` | the source line and the marks |
| `-fno-diagnostics-show-line-numbers` | the line numbers beside the source |
| `-fno-diagnostics-fixit-info` | suggested fixes |
| `-fno-diagnostics-show-option` | the warning's name |
| `-fno-show-column` | the column |
| `-fno-show-source-location` | the file, line, and column |

`-fdiagnostics-absolute-paths` prints full paths, for an editor that doesn't know which directory the build ran in. `-fdiagnostics-text-art-charset=ascii` draws with plain characters for a terminal that can't show others.
