# Second declaration without `dllimport`: `-Winconsistent-dllimport`

You declare a function from a DLL twice, and only the first declaration says `__declspec(dllimport)`.

```cpp
__declspec(dllimport) void write_log(const char *);

void write_log(const char *);

void start() { write_log("started"); }
```

```console
$ v++ --target=x86_64-pc-windows-msvc -c log.cpp
log.cpp:3:6: warning: 'write_log' redeclared without 'dllimport' attribute: previous 'dllimport' ignored [-Winconsistent-dllimport]
    3 | void write_log(const char *);
      |      ^
1 warning generated.
```

`v++` then forgets that the function is in a DLL. Usually the program still links, but each call takes a detour. Remove the second declaration:

```cpp
__declspec(dllimport) void write_log(const char *);

void start() { write_log("started"); }
```

It often happens when you declare a function yourself that a header already has. If your own file defines the function, the first declaration is the wrong one: it's for the programs that use your DLL. Most headers have a macro that's `dllexport` in one case and `dllimport` in the other.

## Turn it on or off

In C++ for Windows, it's on by default. `-Wno-inconsistent-dllimport` turns it off.
