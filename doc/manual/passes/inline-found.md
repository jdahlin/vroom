# `inline-found`

`inline-found` inlines a call when an earlier pass has found out which function it calls. That happens for a virtual call on an object that was just created, or for a function from a constant table. The passes then start again from `canon`, so that the new code gets the full treatment.

## Example

```cpp
struct Ops { int (*run)(int); };

static int twice(int x) { return x * 2; }
static const Ops ops = {twice};
static int call(const Ops *o, int x) { return o->run(x); }

int f(int x) {
  return call(&ops, x);
}
```

Compiled with `-O2`, the function looks like this in VIR before `inline-found` runs:

```rust hl_lines="6"
func @_Z1fi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = ext.4u v1
  v3:i64 = call @_ZL5twicei %s0 (v2)
  v4:i32 = trunc v3
  v5:i64 = ext.4u v4
  ret v5
}
```

And after:

```rust hl_lines="2 7-14"
func @_Z1fi %s0 {
  slot $0 size 4 align 4 hint 0
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = ext.4u v1
  v3:i32 = trunc v2
  store.4 $0, v3 align 4
  v4:i64 = load.4s $0 align 4 tag 3
  v5:i32 = trunc v4
  v6:i32 = mul v5, 2 nsw
  v7:i64 = ext.4u v6
  br b1(v7)
b1(v8:i64):
  v9:i32 = trunc v8
  v10:i64 = ext.4u v9
  ret v10
}
```

## Notes

The passes start again at most four times for one function.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-inline-found`.

## Source

The pass is in [`src/codegen/vir/build-attempt.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/build-attempt.cpp) and [`src/vir/inline.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/inline.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
