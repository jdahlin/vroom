# Microsoft's extensions: `-fms-extensions`

`-fms-extensions` accepts code that was written for Visual C++. You get `__declspec`, types such as `__int64`, and structures used as unnamed members.

```cpp
__int64 big;
__declspec(noinline) int f() { return 1; }
```

Without the option, both lines are errors on Linux. When you compile for Windows with `--target=x86_64-pc-windows-msvc`, it's already on.

If you only need `__declspec`, use `-fdeclspec`. `-fms-compatibility` goes further, and copies some behavior of Visual C++ that isn't standard C++.
