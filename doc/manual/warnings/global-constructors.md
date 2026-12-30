# Code that runs before or after `main`: `-Wglobal-constructors`

You have a global object whose constructor runs before `main`.

```cpp
struct Log {
  Log();
  void write(const char *text);
};

Log log;
```

```console
$ v++ -Wglobal-constructors -c log.cpp
log.cpp:6:5: warning: declaration requires a global constructor [-Wglobal-constructors]
    6 | Log log;
      |     ^
1 warning generated.
```

Every such object makes the program start a little slower. The order between files isn't defined either, so one that uses another can find it not constructed yet. Creating the object at its first use avoids both:

```cpp
struct Log {
  Log();
  void write(const char *text);
};

Log &log() {
  static Log instance;
  return instance;
}
```

A `constexpr` constructor also works, since the compiler then does the job.

`-Wexit-time-destructors` is the counterpart for destructors that run after `main`. Those cause trouble when a thread still uses the object. It also reports a `static` object in a function.

## Turn it on or off

It's off by default, and `-Wall` doesn't include it. `-Wglobal-constructors` turns it on. `-Wno-global-constructors` turns it off.
