# Text in a `char *`: `-Wwritable-strings`

You store the address of a text in quotes in a `char *`. The text can't be changed, and the pointer says that it can.

```cpp
char *greeting = "hello";
```

```console
$ v++ -c greet.cpp
greet.cpp:1:18: warning: ISO C++11 does not allow conversion from string literal to 'char *' [-Wwritable-strings]
    1 | char *greeting = "hello";
      |                  ^
1 warning generated.
```

Writing through the pointer crashes the program on most systems. Add `const`:

```cpp
const char *greeting = "hello";
```

If you want text that you can change, make an array, which gets its own copy: `char greeting[] = "hello";`.

C++ has forbidden the conversion since C++11, and other compilers may refuse it. In C it's allowed, and `v++` doesn't warn there.

## Turn it on or off

In C++, it's on by default. `-Wno-writable-strings` turns it off. In C, `v++` doesn't give it.
