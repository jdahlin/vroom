# Template that you can't specialize: `-Winvalid-specialization`

You've specialized a template whose author marked it as closed.

```cpp
template <class T>
struct [[clang::no_specializations("overload size_of() instead")]] SizeOf {
  static const int value = sizeof(T);
};

struct Packet { char data[10]; };

template <> struct SizeOf<Packet> {
  static const int value = 8;
};
```

```console
$ v++ -c size.cpp
size.cpp:8:20: error: 'SizeOf' cannot be specialized: overload size_of() instead [-Winvalid-specialization]
    8 | template <> struct SizeOf<Packet> {
      |                    ^
1 error generated.
```

Other code relies on the template meaning the same for every type. The text in the message is the author's advice, so do what it says. The standard library's type traits have the same rule. You can't say that your class is an integer by specializing `std::is_integral`.

You can turn the check off, but don't expect the rest of the library to work with your version.

## Turn it on or off

In C++, it's an error by default. `-Wno-error=invalid-specialization` makes it a warning. `-Wno-invalid-specialization` accepts the code without a word.
