# Trace calls: `-finstrument-functions`

With `-finstrument-functions`, the program calls a function of yours each time it enters or leaves another. You can use it to write a simple tracer or profiler.

```cpp
#include <cstdio>

#define NO_TRACE __attribute__((no_instrument_function))

extern "C" {
NO_TRACE void __cyg_profile_func_enter(void *f, void *caller) { std::puts("enter"); }
NO_TRACE void __cyg_profile_func_exit(void *f, void *caller) { std::puts("exit"); }
}

void work() { std::puts("working"); }

int main() { work(); }
```

```console
$ v++ -finstrument-functions trace.cpp -o trace
$ ./trace
enter
enter
working
exit
exit
```

The two functions get the address of the function and of its caller, which `addr2line` can turn into names. Mark them `no_instrument_function`, or they call themselves forever.
