# Messages for programs: `-fdiagnostics-format`

`-fdiagnostics-format` prints messages in a form that another program can read.

| Format | What it's for |
| --- | --- |
| `text` | people; this is the default |
| `clang` | tools that read clang's messages |
| `json` | scripts, with one object per message |
| `sarif` | code review systems, GitHub among them |

A message in JSON has the file, line, column, level, and text as separate fields, so you don't need to take the text apart.

Often you want both: something to read in the terminal, and a file for a tool. `-fdiagnostics-add-output` writes a file and leaves the terminal alone:

```sh
v++ -c main.cpp -fdiagnostics-add-output=sarif:file=main.sarif
```

It takes `sarif` and `html`, and you can give it more than once.
