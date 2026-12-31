# Reading a message

Messages from `v++` look like clang's, so editors and build tools that understand clang can jump to the right line:

```text
file:line:column: level: text [-Wname]
```

A name in brackets at the end belongs to a warning you can turn off. [Warnings](warnings.md) says how.

## Get an explanation

Some messages have a longer explanation, with an example and a fix. To find it, ask for the message's ID and then for the explanation:

```sh
v++ -x c -c foo.c -fdiagnostics-show-id
v++ --explain=err_expected
```

The explanations are also on this site, next to this page. They cover C so far. Most C++ messages share the ID `vcc_diag`, which has no explanation.

## Change how messages look

| Option | Effect |
| --- | --- |
| `-fdiagnostics-style=STYLE` | chooses the layout: `vcc`, `clang`, or `narrated` |
| `-fdiagnostics-format=FORMAT` | chooses the format: `text` and `clang` for people, `json` and `sarif` for programs |
| `-fdiagnostics-add-output=KIND:file=PATH` | also writes the messages to `PATH`, as `sarif` or `html` |
| `-fdiagnostics-color=WHEN` | uses color `always`, `never`, or `auto` |

## Fix mistakes automatically

When a message suggests a fix that's certain to be right, such as a missing semicolon, `--fix` makes the change in your source file. Commit your work first, so that you can see what changed.
