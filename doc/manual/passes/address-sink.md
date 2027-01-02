# `address-sink`

`address-sink` moves the computation of an address to right before the load or store that uses it. The code generator can then fold it into the instruction, as in `movl (%rdi,%rsi,4), %eax`.

## Example

```cpp
void add(int *a, const int *b, long i, long j, int x) {
  a[i] = b[j] * x + b[i];
}
```

Compiled with `-O1`, the function looks like this in VIR before `address-sink` runs:

```rust
func @_Z3addPiPKilli %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i64 = param 4.0
  v5:i32 = trunc v4
  v6:i64 = mul v3, 4 nsw
  v7:ptr = ptradd v1, v6
  v8:i32 = load.4u v7 align 4 tag 3
  v9:i32 = mul v8, v5 nsw
  v10:i64 = mul v2, 4 nsw
  v11:ptr = ptradd v1, v10
  v12:i32 = load.4u v11 align 4 tag 3
  v13:i32 = add v9, v12 nsw
  v14:ptr = ptradd v0, v10
  store.4 v14, v13 align 4 tag 3
  ret
}
```

And after:

```rust hl_lines="17"
func @_Z3addPiPKilli %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i64 = param 4.0
  v5:i32 = trunc v4
  v6:i64 = mul v3, 4 nsw
  v7:ptr = ptradd v1, v6
  v8:i32 = load.4u v7 align 4 tag 3
  v9:i32 = mul v8, v5 nsw
  v10:i64 = mul v2, 4 nsw
  v11:ptr = ptradd v1, v10
  v12:i32 = load.4u v11 align 4 tag 3
  v13:i32 = add v9, v12 nsw
  v14:i64 = mul v2, 4 nsw
  v15:ptr = ptradd v0, v14
  store.4 v15, v13 align 4 tag 3
  ret
}
```

## Notes

On arm64, one instruction can add an index to an address, or a constant, but not both. So an index moves only if it's added without a scale, or scaled by the size of the number in memory. If the address it's added to is itself a sum, that sum is computed once for all the accesses that share it.

For x86-64, other passes place addresses from `-O2`, and this one doesn't run.

## When it runs

For x86-64, it runs at `-O0`, `-O1` and `-Og`. For arm64, it runs at every level except `-O0`. It doesn't run for WebAssembly.

It runs more than once, and each place in the pipeline has a name of its own: `address-sink`, `address-sink-late`, and `address-sink-indexes`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-address-sink,-address-sink-late,-address-sink-indexes`.

## Source

The pass is in [`src/vir/pass/address-sink.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/address-sink.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/address-sink`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/address-sink).
