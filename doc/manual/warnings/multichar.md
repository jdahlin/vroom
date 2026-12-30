# Several characters in single quotes: `-Wmultichar`

You've put more than one character between single quotes.

```cpp
int unit = 'cm';
```

```console
$ v++ -c unit.cpp
unit.cpp:1:12: warning: multi-character character constant [-Wmultichar]
    1 | int unit = 'cm';
      |            ^
1 warning generated.
```

That's allowed, and the result is a number made from the character codes, but each compiler can choose which number. Text goes in double quotes:

```cpp
const char *unit = "cm";
```

Some file formats identify their parts with four characters stored as a number. For those, `v++` gives the same value as clang and GCC. In C++, a constant with exactly four characters gives no warning unless you ask for it with `-Wfour-char-constants`.

## Turn it on or off

It's on by default in C and C++. `-Wno-multichar` turns it off.
