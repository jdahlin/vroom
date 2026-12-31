# Code that runs after `main`: `-Wexit-time-destructors`

You have an object with a destructor that runs when the program ends.

```cpp
struct Log { ~Log(); void write(const char *); };

Log &log() {
  static Log instance;
  return instance;
}
```

```console
$ v++ -Wexit-time-destructors -c log.cpp
log.cpp:4:14: warning: declaration requires an exit-time destructor [-Wexit-time-destructors]
    4 |   static Log instance;
      |              ^
1 warning generated.
```

That's a problem if a thread still uses the object, or if another destructor does. When nothing needs to be cleaned up, don't destroy it:

```cpp
struct Log { ~Log(); void write(const char *); };

Log &log() {
  static Log &instance = *new Log;
  return instance;
}
```

The system takes back the memory when the program ends. The warning is meant for libraries and large programs that avoid such destructors altogether. [`-Wglobal-constructors`](global-constructors.md) finds code that runs before `main`.

## Turn it on or off

It's off by default, and `-Wall` doesn't include it. `-Wexit-time-destructors` turns it on. `-Wno-exit-time-destructors` turns it off.
