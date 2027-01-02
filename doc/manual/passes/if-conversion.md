# `if-conversion`

`if-conversion` replaces a branch that chooses between two values with a `select`. That becomes a conditional move, which can't be mispredicted.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/if-conversion.svg"
</figure>

## Example

```cpp
int larger(int a, int b) {
  int r;
  if (a > b)
    r = a;
  else
    r = b;
  return r;
}
```

Compiled with `-O2`, the function looks like this in VIR before `if-conversion` runs:

```rust hl_lines="8 10-13"
func @_Z6largerii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = icmp.sgt v2, v3
  brif v4, b1, b2
b1:
  br b3(v2)
b2:
  br b3(v3)
b3(v5:i32):
  v6:i64 = ext.4u v5
  ret v6
}
```

And after:

```rust hl_lines="8-9"
func @_Z6largerii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = icmp.sgt v2, v3
  v5:i32 = select v4, v2, v3
  br b1
b1:
  v6:i64 = ext.4u v5
  ret v6
}
```

## Notes

Each way may hold at most two cheap instructions (four on arm64, where the negation of a float is one of them), and none that could fail, such as a load from an unknown address. On arm64, one load is allowed if its address can always be read, as in an object that the function has by reference: `std::string` loads its pointer whether it's long or not, and selects. Two loads are allowed right beside something that's already been loaded: a comparison of two keys loads the second ones along with the first. `if (p && q) x = y` becomes one select there, and the processor makes the second comparison depend on the first. If both ways only load, from the same object at two fixed offsets, as in `bit ? n->right : n->left`, one load remains, and only its offset is selected. A choice of where the next round of a loop loads from stays a branch, because the processor can guess it and start loading early. On arm64, a binary search is the exception: each step moves one end or the other, which the processor can't guess, so both ends become selects. A search by two keys that keeps a start and a count, as `std::lower_bound` does, becomes selects too. By one key it stays a branch.

On arm64, a loop that adds to a sum only under a condition, as in `if (v) set |= 1 << v`, selects what it adds, or 0, and then always adds. Each round then waits for one operation of the round before, and [`vectorize`](vectorize.md) can take the sum. This also works for a difference, an `or` and a `xor` of integers.

A value that each round of a loop keeps or replaces, such as a running minimum, becomes a select on arm64 when it's an integer. It stays a branch when it's a floating-point number, because each round would then wait four cycles or more for the round before, or when the branch chooses more than two such values.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `if-conversion` and `if-conversion-sunk`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-if-conversion,-if-conversion-sunk`.

## Source

The pass is in [`src/vir/pass/if-conversion.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/if-conversion.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/if-conversion`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/if-conversion).
