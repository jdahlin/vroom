# Unfinished quotes: `-Winvalid-pp-token`

There's a single or double quote on the line without its partner.

```cpp
#define NOTE don't change this

int version = 2;
```

```console
$ v++ -c note.cpp
note.cpp:1:17: warning: missing terminating ' character [-Winvalid-pp-token]
    1 | #define NOTE don't change this
      |                 ^
1 warning generated.
```

In a macro, this is only a warning until you use it. In code, it's an error. Put the text in double quotes:

```cpp
#define NOTE "don't change this"

int version = 2;
```

It also happens to ordinary text between `#if 0` and `#endif`, because the preprocessor still reads it. Use a comment for text.

## Turn it on or off

It's on by default in C and C++. `-Wno-invalid-pp-token` turns it off.
