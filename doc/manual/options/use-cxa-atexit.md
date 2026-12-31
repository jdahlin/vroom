# How global objects are destroyed: `-fno-use-cxa-atexit`

A global object is destroyed when the program ends. Its destructor has to be registered for that, right after the constructor has run.

```cpp
struct Log { Log(); ~Log(); };

Log log;
```

`v++` does that with `__cxa_atexit`, a function in the C library that also knows which shared library an object belongs to. If the program unloads the library with `dlclose`, its objects are destroyed at that point.

With `-fno-use-cxa-atexit`, it calls `atexit` from standard C. Use it on a system whose C library doesn't have `__cxa_atexit`, such as some small embedded ones.

Don't use it for a shared library that can be unloaded. Whether the destructors then run at the right time is up to the C library.
