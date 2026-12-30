# Diagnostics

A message has the form that clang's have, so editors and build tools can read it:

```text
file:line:column: level: text [-Wflag]
```

## Explanations

Some diagnostics have a page with the cause, the fix and an example. The pages under this one are the same text that `v++ --explain=ID` prints. `-fdiagnostics-show-id` shows the ID in each message.

```sh
v++ -x c -c foo.c -fdiagnostics-show-id
v++ --explain=err_expected
```

C messages have IDs. C++ messages mostly share one, `vcc_diag`, which has no page yet. `v++` compiles a `.c` file as C++ unless `-x c` says otherwise, as `clang++` does.

## How messages look

| Option | What |
| --- | --- |
| `-fdiagnostics-style=STYLE` | `vcc`, `clang` or `narrated` |
| `-fdiagnostics-format=FORMAT` | for people or programs: `text`, `clang`, `json` or `sarif` |
| `-fdiagnostics-add-output=KIND:file=PATH` | write the messages to `PATH` too, as `sarif` or `html` |
| `-fdiagnostics-color=WHEN` | `always`, `never` or `auto` |
| `--fix` | apply the fixes that messages suggest |
