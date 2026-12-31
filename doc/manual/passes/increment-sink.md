# `increment-sink`

`increment-sink` moves the addition in `p++` behind the last use of the old `p`. The old and the new value can then share a register.

## Example

```cpp
void copy(char *to, const char *from) {
  do {
    *to++ = *from;
  } while (*from++);
}
```

Compiled with `-O2`, the function looks like this in VIR before `increment-sink` runs:

```rust hl_lines="8"
func @_Z4copyPcPKc %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  br b1(v0, v1)
b1(v2:ptr, v3:ptr):
  v4:i32 = load.1s v3
  v5:ptr = ptradd v2, 1
  store.1 v2, v4
  v6:ptr = ptradd v3, 1
  v7:i32 = load.1s v3
  v8:i32 = icmp.ne v7, 0
  brif v8, b2, b3
b2:
  br b1(v5, v6)
b3:
  ret
}
```

And after:

```rust hl_lines="12"
func @_Z4copyPcPKc %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  br b1(v0, v1)
b1(v2:ptr, v3:ptr):
  v4:i32 = load.1s v3
  store.1 v2, v4
  v5:ptr = ptradd v2, 1
  v6:i32 = load.1s v3
  v7:i32 = icmp.ne v6, 0
  v8:ptr = ptradd v3, 1
  brif v7, b2, b3
b2:
  br b1(v5, v8)
b3:
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-sink-increments`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/increment-sink.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/increment-sink.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/increment-sink`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/increment-sink).
