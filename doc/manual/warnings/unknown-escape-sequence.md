# Unknown backslash sequence: `-Wunknown-escape-sequence`

You've written a backslash in a text before a letter that doesn't go with it. The backslash is dropped.

```cpp
const char *pattern = "\d+";
```

```console
$ v++ -c pattern.cpp
pattern.cpp:1:24: warning: unknown escape sequence '\d' [-Wunknown-escape-sequence]
    1 | const char *pattern = "\d+";
      |                        ^
1 warning generated.
```

The program gets `d+`. It's a common mistake with regular expressions and Windows paths. Write the backslash twice, or use a raw string in C++:

```cpp
const char *pattern = "\\d+";
const char *raw = R"(\d+)";
```

## Turn it on or off

It's on by default in C and C++. `-Wno-unknown-escape-sequence` turns it off.
