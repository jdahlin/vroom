# C-style cast: `-Wold-style-cast`

You've used a cast in the style of C.

```cpp
int share(double total) { return (int)(total / 3); }
```

```console
$ v++ -Wold-style-cast -c share.cpp
share.cpp:1:34: warning: use of old-style cast [-Wold-style-cast]
    1 | int share(double total) { return (int)(total / 3); }
      |                                  ^
1 warning generated.
```

`(int)x` tries several kinds of cast in turn. If a type changes later, it can silently become one that you didn't want, such as one that removes `const`. The casts of C++ say which kind you mean, and you can search for them:

```cpp
int share(double total) { return static_cast<int>(total / 3); }
```

`v++` doesn't warn about casts in system headers, or about `(void)x`.

## Turn it on or off

It's off by default, and `-Wall` doesn't include it. `-Wold-style-cast` turns it on. `-Wno-old-style-cast` turns it off.
