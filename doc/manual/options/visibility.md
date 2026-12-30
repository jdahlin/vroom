# Visible symbols: `-fvisibility`

Every function in a shared library is visible to the programs that use it, unless you say otherwise. `-fvisibility=hidden` turns that around: only what you mark is visible.

```cpp
int helper() { return 1; }
__attribute__((visibility("default"))) int api() { return helper(); }
```

```sh
v++ -fPIC -shared -fvisibility=hidden library.cpp -o library.so
```

Programs can call `api` and can't see `helper`. That leaves you free to change `helper`. It can also make the library faster, because calls inside it no longer have to allow for someone replacing the function.

`-fvisibility-inlines-hidden` hides only inline member functions. That's an easier step for an existing C++ library, since programs have their own copies of those.

If a class is thrown as an exception from the library, or used with `dynamic_cast` on both sides, mark it as visible too.
