# `unlikely-arms`

`unlikely-arms` marks the way out of a branch that programs seldom take. The code generator then puts it behind the rest, so that the usual path has no jump over it.

## Example

```cpp
struct Object { long count; };
void destroy(Object *);
void next();

void release(Object *o) {
  if (--o->count == 0)
    destroy(o);
  next();
}
```

Compiled with `-O2`, the function looks like this in VIR before `unlikely-arms` runs:

```rust hl_lines="9"
func @_Z7releaseP6Object %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = load.8u v0 align 8 tag 4
  v2:i64 = sub v1, 1 nsw
  v3:i32 = icmp.eq v2, 0
  store.8 v0, v2 align 8 tag 4
  brif v3, b1, b2
b1:
  call @_Z7destroyP6Object %s0 (v0)
  br b2
b2:
  call @_Z4nextv %s1 ()
  ret
}
```

And after:

```rust hl_lines="9"
func @_Z7releaseP6Object %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = load.8u v0 align 8 tag 4
  v2:i64 = sub v1, 1 nsw
  v3:i32 = icmp.eq v2, 0
  store.8 v0, v2 align 8 tag 4
  brif v3, b1, b2
b1 cold:
  call @_Z7destroyP6Object %s0 (v0)
  br b2
b2:
  call @_Z4nextv %s1 ()
  ret
}
```

## Notes

It knows two such cases: a short piece of code for a negative number, and one for a count in memory that has just reached zero, as when the last reference to an object goes away.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-unlikely-arms`.

## Source

The pass is in [`src/vir/pass/unlikely-arms.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unlikely-arms.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unlikely-arms`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unlikely-arms).
