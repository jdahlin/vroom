# `dead-stores`

`dead-stores` removes a store to a frame slot that nothing reads, and the slot with it.

## Example

```c
int answer(void) {
  return 42;
}
```

Compiled as C with `-O0`, the function looks like this in VIR before `dead-stores` runs:

```rust hl_lines="2 4"
func @answer %s0 {
  slot $0 size 8 align 8 hint -4611686018427387904
b0:
  store.8 $0, 42:i64 align 8
  br b1
b1:
  ret 42:i64
}
```

And after:

```rust
func @answer %s0 {
b0:
  br b1
b1:
  ret 42:i64
}
```

## Notes

A `volatile` store always stays. At `-O0`, so do the stores to your named variables.

## When it runs

It runs at every level. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `dead-stores`, `dead-stores-again`, and `dead-stores-moved`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-dead-stores-again,-dead-stores-moved`.

## Source

The pass is in [`src/vir/pass/dead-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/dead-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/dead-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/dead-stores).
