# Memory order that doesn't fit: `-Watomic-memory-ordering`

You've given an atomic operation a memory order that it can't have.

```cpp
bool ready(const bool *flag) {
  return __atomic_load_n(flag, __ATOMIC_RELEASE);
}
```

```console
$ v++ -c flag.cpp
flag.cpp:2:32: warning: memory order argument to atomic operation is invalid [-Watomic-memory-ordering]
    2 |   return __atomic_load_n(flag, __ATOMIC_RELEASE);
      |                                ^
1 warning generated.
```

`release` is for writes: it makes what you wrote before visible to others. The matching order for a read is `acquire`:

```cpp
bool ready(const bool *flag) {
  return __atomic_load_n(flag, __ATOMIC_ACQUIRE);
}
```

If you're unsure, use `__ATOMIC_SEQ_CST`, which fits every operation. It's also the easiest to reason about, and what `std::atomic` uses when you don't choose.

## Turn it on or off

In C++, it's on by default. `-Wno-atomic-memory-ordering` turns it off. In C, `v++` doesn't give it.
