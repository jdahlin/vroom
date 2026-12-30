# `fill-loops`

`fill-loops` replaces a loop that fills memory with one byte by a call of `memset`, and one that copies to an object of its own by a call of `memcpy`. The library's versions handle 32 bytes and more at a time.

## Example

```cpp
void clear(char *first, char *last) {
  for (; first != last; ++first)
    *first = 0;
}
```

Compiled with `-O2`, the function looks like this in VIR before `fill-loops` runs:

```rust hl_lines="5 10"
func @_Z5clearPcS_ %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  br b1(v0)
b1(v2:ptr):
  v3:i32 = icmp.ne v2, v1
  brif v3, b2, b3
b2:
  store.1 v2, 0:i32
  v4:ptr = ptradd v2, 1
  br b1(v4) finite
b3:
  ret
}
```

And after:

```rust hl_lines="5-6 15-20"
func @_Z5clearPcS_ %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i32 = icmp.ne v0, v1
  brif v2, b4, b5
b1(v3:ptr):
  v4:i32 = icmp.ne v3, v1
  brif v4, b2, b3
b2:
  v5:ptr = ptradd v3, 1
  br b1(v5) finite
b3:
  ret
b4:
  v6:i64 = psub v1, v0
  call @memset %s1 (v0, 0:i64, v6)
  br b1(v0)
b5:
  br b1(v0)
}
```

## Notes

With `-ffreestanding` or `-fno-builtin`, the loop stays, because there might be no library to call.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-fill-loops`.

## Source

The pass is in [`src/vir/pass/fill-loops.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/fill-loops.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/fill-loops`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/fill-loops).
