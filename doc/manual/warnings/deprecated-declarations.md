# Use of something deprecated: `-Wdeprecated-declarations`

You use something that its author has marked as deprecated. It still works, but may be gone in a later version.

```cpp
[[deprecated("use open_file()")]] int open_old(const char *name);
int open_file(const char *name);

int open_log() { return open_old("log.txt"); }
```

```console
$ v++ -c open.cpp
open.cpp:4:25: warning: 'open_old' is deprecated: use open_file() [-Wdeprecated-declarations]
    1 | [[deprecated("use open_file()")]] int open_old(const char *name);
      |                                       - 'open_old' has been explicitly marked deprecated here
  ...
    4 | int open_log() { return open_old("log.txt"); }
      |                         ^
open.cpp:1:39: note: 'open_old' has been explicitly marked deprecated here
1 warning generated.
```

The text often names the replacement:

```cpp
[[deprecated("use open_file()")]] int open_old(const char *name);
int open_file(const char *name);

int open_log() { return open_file("log.txt"); }
```

After an update of a library you can get many of these at once. If you treat warnings as errors, use `-Wno-error=deprecated-declarations`, so that you still see them but your build doesn't stop.

You can mark a class, variable, or namespace member the same way, with `[[deprecated]]`.

## Turn it on or off

It's on by default in C and C++. `-Wno-deprecated-declarations` turns it off.
