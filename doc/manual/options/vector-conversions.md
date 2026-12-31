# Conversions between vectors: `-flax-vector-conversions`

This option decides whether one SIMD vector type can turn into another of the same size without a cast.

```cpp
typedef int Ints __attribute__((vector_size(16)));
typedef float Floats __attribute__((vector_size(16)));

Ints convert(Floats x) {
  return x;
}
```

The conversion keeps the bits and doesn't change `1.0f` into `1`. That's rarely what someone who writes this has in mind, so a stricter setting can find real mistakes.

| Setting | Converts without a cast |
| --- | --- |
| `all` | any two vectors of the same size, which is the default |
| `integer` | vectors of integers |
| `none` | nothing |

With `integer` or `none`, the example is an error. If you do want the bits, write `(Ints)x`. To convert the numbers, use `__builtin_convertvector(x, Ints)`.
