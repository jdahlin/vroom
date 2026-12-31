# Errors from math functions: `-fno-math-errno`

The C standard lets functions such as `sqrt` set `errno` when you pass them something they can't handle. Almost no program checks. `-fno-math-errno` drops that promise, so that `sqrt` can become one instruction instead of a possible call.

```cpp
errno = 0;
double r = std::sqrt(-1.0);
bool failed = errno == EDOM;
```

Without the option `failed` is true. With it, `failed` is false, but `r` is NaN either way, so you can test for that with `std::isnan(r)`.

It's one of the safest ways to speed up numeric code. On macOS it's the default, since the C library there never sets `errno` for these.
