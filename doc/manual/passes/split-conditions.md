# `split-conditions`

`split-conditions` makes two branches of one that tests `a && b` or `a || b`, when the program says which way is likely.

## Example

```cpp
static inline bool both(int a, int b) { return a > 0 && b > 0; }
int slow(int);

int pick(int a, int b, int *p) {
  if (__builtin_expect(both(a, b), 1))
    return *p;
  return slow(a);
}
```

Compiled with `-O2`, the function looks like this in VIR before `split-conditions` runs:

```rust hl_lines="10 11 13 14 15 16 17 18 19"
func @_Z4pickiiPi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:ptr = param 2.0
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = icmp.sgt v4, 0
  v6:i32 = icmp.sgt v3, 0
  v7:i32 = select v6, v5, 0
  brif v7, b1, b2 likely
b1:
  v8:i64 = load.4u v2 align 4 tag 3
  ret v8
b2 cold:
  v9:i64 = call @_Z4slowi %s1 (v0)
  v10:i32 = trunc v9
  v11:i64 = ext.4u v10
  ret v11
}
```

And after:

```rust hl_lines="10 12 13 14 15 16 17 18 19 20"
func @_Z4pickiiPi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:ptr = param 2.0
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = icmp.sgt v4, 0
  v6:i32 = icmp.sgt v3, 0
  brif v6, b1, b3 likely
b1:
  brif v5, b2, b3 likely
b2:
  v7:i64 = load.4u v2 align 4 tag 3
  ret v7
b3 cold:
  v8:i64 = call @_Z4slowi %s1 (v0)
  v9:i32 = trunc v8
  v10:i64 = ext.4u v9
  ret v10
}
```

## Notes

The two conditions end up in one value when they come from an inline function. Testing that value means computing both of them. With two branches, the second condition is computed only when the first one doesn't decide, and the processor needs no instruction to put them together.

Without `__builtin_expect` or `[[likely]]`, the pass leaves the branch alone.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-split-conditions`.

## Source

The pass is in [`src/vir/pass/split-conditions.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/split-conditions.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/split-conditions`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/split-conditions).
