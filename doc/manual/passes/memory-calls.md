# `memory-calls`

`memory-calls` copies or clears a few bytes in place of calling `memcpy`, `memmove` or `memset`. A call costs more than the two or three instructions that a small copy needs.

## Example

```cpp
#include <string.h>

void clear(char *p) {
  memset(p, 0, 16);
}

void copy(char *to, const char *from) {
  memmove(to, from, 8);
}
```

Compiled with `-O2`, `clear` looks like this in VIR before `memory-calls` runs:

```rust hl_lines="8"
func @_Z5clearPc %s0 {
  slot $0 size 8 align 8
b0:
  v0:ptr = param 0.0
  store.8 $0, v0 align 8
  v1:ptr = load.8 $0 align 8 tag 9
  v2:i64 = ext.4u 0:i32
  v3:ptr = call @memset %s1 (v1, v2, 16:i64)
  ret
}
```

And after:

```rust hl_lines="8-12"
func @_Z5clearPc %s0 {
  slot $0 size 8 align 8
b0:
  v0:ptr = param 0.0
  store.8 $0, v0 align 8
  v1:ptr = load.8 $0 align 8 tag 9
  v2:i64 = ext.4u 0:i32
  v3:i64 = and v2, 255
  v4:i64 = mul v3, 72340172838076673
  store.8 v1, v4
  v5:ptr = ptradd v1, 8
  store.8 v5, v4
  ret
}
```

## Notes

The limits are 128 bytes for `memcpy`, 32 for `memmove` and `memset`, and 256 for a `memset` to zero. The checked forms that `_FORTIFY_SOURCE` calls lose a check that can't fail, so `__strcpy_chk` becomes `strcpy` when the size isn't known. With `-fno-builtin` or `-ffreestanding`, the calls stay.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `memory-calls`, `memory-calls-again` and `memory-calls-answered`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-memory-calls,-memory-calls-again,-memory-calls-answered`.

## Source

The pass is in [`src/vir/pass/memory-calls.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/memory-calls.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/memory-calls`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/memory-calls).
