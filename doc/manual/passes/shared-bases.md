# `shared-bases`

`shared-bases` adds a base and an index once for several loads and stores that are close together, and gives each of them an offset of its own. On arm64, an address is a register plus an index or a register plus an offset, but not all three.

## Example

```cpp
int sum(const int *p, long i) {
  return p[i] + p[i + 1] + p[i + 2];
}
```

Compiled with `-O2` for arm64, the function looks like this in VIR before `shared-bases` runs:

```rust hl_lines="9-11 14-16"
func @_Z3sumPKil %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = mul v1, 4 nsw
  v3:ptr = ptradd v0, v2
  v4:i32 = load.4u v3 align 4 tag 3
  v5:i64 = mul v1, 4
  v6:i64 = add v5, 4
  v7:ptr = ptradd v0, v6
  v8:i32 = load.4u v7 align 4 tag 3
  v9:i32 = add v4, v8 nsw
  v10:i64 = add v5, 8
  v11:ptr = ptradd v0, v10
  v12:i32 = load.4u v11 align 4 tag 3
  v13:i32 = add v9, v12 nsw
  v14:i64 = ext.4u v13
  ret v14
}
```

And after:

```rust hl_lines="8 11"
func @_Z3sumPKil %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = mul v1, 4
  v3:ptr = ptradd v0, v2
  v4:i32 = load.4u v3 align 4 tag 3
  v5:ptr = ptradd v3, 4
  v6:i32 = load.4u v5 align 4 tag 3
  v7:i32 = add v4, v6 nsw
  v8:ptr = ptradd v3, 8
  v9:i32 = load.4u v8 align 4 tag 3
  v10:i32 = add v7, v9 nsw
  v11:i64 = ext.4u v10
  ret v11
}
```

The offsets are part of the loads, and the first two loads become one `ldp`.

## Notes

The rounds of an unrolled loop look like this. Each array that the loop reads needs a sum of its own, so the pass leaves a block alone when the sums would cost more than the additions that they replace.

On x86-64, one address can have a base, an index and an offset. There, [`address-offsets`](address-offsets.md) puts them together.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It only works for arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-shared-bases`.

## Source

The pass is in [`src/vir/pass/shared-bases.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/shared-bases.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/shared-bases`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/shared-bases).
