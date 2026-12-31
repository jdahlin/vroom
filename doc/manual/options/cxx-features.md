# Single C++ features: `-fchar8_t`, `-fno-operator-names`, and others

These turn one feature of C++ on or off, whatever [`-std`](language-standard.md) says. They're for moving old code to a newer edition in steps.

| Option | Effect |
| --- | --- |
| `-fno-char8_t` | `u8"text"` is made of `char`, as before C++20 |
| `-fchar8_t` | gives you `char8_t` before C++20 |
| `-fno-operator-names` | `and`, `or`, and `not` are ordinary names |
| `-fno-aligned-new` | `new` ignores alignment beyond what the C library gives |
| `-fno-sized-deallocation` | `delete` doesn't pass the size of the object |
| `-fcheck-new` | `new` checks for null, for an allocator that returns it |
| `-fno-use-cxa-atexit` | registers destructors of global objects with plain `atexit` |

`-fno-char8_t` is the one you're most likely to need. In C++20, this stopped compiling:

```cpp
const char *text = u8"naïve";
```

With the option it compiles again, and you can fix such lines one at a time.
