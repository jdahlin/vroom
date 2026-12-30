# Undefined name in `#if`: `-Wundef`

You use a name in `#if` that isn't defined. The preprocessor takes it as 0 and says nothing, unless you ask.

```cpp
void start();

#if ENABLE_TRACING
void trace(const char *text);
#endif
```

```console
$ v++ -Wundef -DENABLE_TRACE=1 -c trace.cpp
trace.cpp:3:5: warning: 'ENABLE_TRACING' is not defined, evaluates to 0 [-Wundef]
    3 | #if ENABLE_TRACING
      |     ^
1 warning generated.
```

The macro on the command line is `ENABLE_TRACE`, so the function silently disappears. Use the same name in both places:

```sh
v++ -DENABLE_TRACING=1 -c trace.cpp
```

If the macro may be missing, say so: `#if defined(ENABLE_TRACING) && ENABLE_TRACING`.

Neither `-Wall` nor `-Wextra` includes this warning, because many programs rely on the 0.

## Turn it on or off

It's off by default in C and C++, and `-Wall` doesn't include it. `-Wundef` turns it on. `-Wno-undef` turns it off.
