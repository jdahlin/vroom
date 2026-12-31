# `place-blocks`

`place-blocks` places a block where it runs when an earlier pass has left it behind all others.

## Example

```cpp
struct Range { unsigned from, to; };
void miss();

static inline bool holds(const Range *r, unsigned n) {
  return r->from != 0 && n >= r->from;
}

void count(const Range *r, unsigned n, int *c) {
  if (n < r->to || __builtin_expect(holds(r, n), 1))
    ++*c;
  else
    miss();
}
```

[`split-conditions`](split-conditions.md) makes a second branch for `holds`, and puts it at the end of the function. Compiled with `-O2`, the function looks like this in VIR before `place-blocks` runs:

```rust
func @_Z5countPK5RangejPi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:ptr = param 2.0
  v3:i32 = trunc v1
  v4:ptr = ptradd v0, 4
  v5:i32 = load.4u v4 align 4 tag 3
  v6:i32 = icmp.ult v3, v5
  brif v6, b2, b1
b1:
  v7:i32 = load.4u v0 align 4 tag 3
  v8:i32 = icmp.ne v7, 0
  brif v8, b5, b3 likely
b2:
  v9:i32 = load.4u v2 align 4 tag 3
  v10:i32 = add v9, 1 nsw
  store.4 v2, v10 align 4 tag 3
  br b4
b3 cold:
  call @_Z4missv %s1 ()
  br b4
b4:
  ret
b5:
  v11:i32 = icmp.uge v3, v7
  brif v11, b2, b3 likely
}
```

And after:

```rust
func @_Z5countPK5RangejPi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:ptr = param 2.0
  v3:i32 = trunc v1
  v4:ptr = ptradd v0, 4
  v5:i32 = load.4u v4 align 4 tag 3
  v6:i32 = icmp.ult v3, v5
  brif v6, b4, b1
b1:
  v7:i32 = load.4u v0 align 4 tag 3
  v8:i32 = icmp.ne v7, 0
  brif v8, b2, b3 likely
b2:
  v9:i32 = icmp.uge v3, v7
  brif v9, b4, b3 likely
b3 cold:
  call @_Z4missv %s1 ()
  br b5
b4:
  v10:i32 = load.4u v2 align 4 tag 3
  v11:i32 = add v10, 1 nsw
  store.4 v2, v11 align 4 tag 3
  br b5
b5:
  ret
}
```

## Notes

Only the order of the blocks changes. It matters because the next step, which chooses the registers, goes through the blocks in order and takes a jump backward for a loop. Values then seem to be needed for longer than they're, and the function saves registers that it has no use for.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-place-blocks`.

## Source

The pass is in [`src/vir/pass/place-blocks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/place-blocks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/place-blocks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/place-blocks).
