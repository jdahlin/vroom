# `field-masks`

`field-masks` clears the bits of several bit-fields at once when they're assigned one after another.

## Example

```cpp
struct Flags {
  unsigned kind : 3;
  unsigned level : 5;
  unsigned rest : 24;
};

void set(Flags *f, unsigned kind, unsigned level) {
  f->kind = kind;
  f->level = level;
}
```

Compiled with `-O2`, the function looks like this in VIR before `field-masks` runs:

```rust hl_lines="8 9 10 11 12 13"
func @_Z3setP5Flagsjj %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = and v1, 7
  v4:i64 = load.1u v0
  v5:i64 = and v4, -8
  v6:i64 = or v5, v3
  v7:i64 = shl v2, 3
  v8:i64 = and v6, -249
  v9:i64 = or v8, v7
  store.1 v0, v9
  ret
}
```

And after:

```rust hl_lines="8 9 10 11 12"
func @_Z3setP5Flagsjj %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = and v1, 7
  v4:i64 = load.1u v0
  v5:i64 = shl v2, 3
  v6:i64 = and v4, -256
  v7:i64 = or v6, v3
  v8:i64 = or v7, v5
  store.1 v0, v8
  ret
}
```

## Notes

Each assignment clears the bits of its field and then sets them. The fields of one word can share the first of these steps, so a function that fills in five of them needs one mask instead of five.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-field-masks`.

## Source

The pass is in [`src/vir/pass/field-masks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/field-masks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/field-masks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/field-masks).
