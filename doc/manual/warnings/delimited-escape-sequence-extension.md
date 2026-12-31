# Character code in braces: `-Wdelimited-escape-sequence-extension`

You've written a character as `\x{41}`. That's new in C++23, and planned for the C after C23.

```cpp
const char *text = "\x{41}bc";
```

```console
$ v++ -std=c++20 -pedantic -c text.cpp
text.cpp:1:20: warning: delimited escape sequences are a C++23 extension [-Wdelimited-escape-sequence-extension]
    1 | const char *text = "\x{41}bc";
      |                    ^
1 warning generated.
```

Without the braces, the code would swallow the letters that follow it. Two texts next to each other become one, so this works in every version:

```cpp
const char *text = "\x41" "bc";
```

## Turn it on or off

In C and C++, `-pedantic` turns it on, or `-Wdelimited-escape-sequence-extension` alone. `-Wno-delimited-escape-sequence-extension` turns it off. With `-std=c++23`, the form is part of the language.
