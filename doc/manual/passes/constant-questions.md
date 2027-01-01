# `constant-questions`

`constant-questions` answers what `__builtin_constant_p` and `__builtin_object_size` still ask after inlining. Inside a small function, the answer often depends on who calls it. So `v++` keeps the question in the code until the function has been copied into its callers.

## Example

```cpp
int table_of(int);

inline int square(int x) {
  if (__builtin_constant_p(x))
    return x * x;
  return table_of(x);
}

int known() { return square(12); }
int unknown(int x) { return square(x); }
```

`known` returns 144, without a call. The [`simplify`](simplify.md) pass sees that `x` is 12 there, and answers yes. In `unknown`, nobody can tell. With `-O2`, it looks like this before `constant-questions` runs:

```rust hl_lines="6"
func @_Z7unknowni %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = ext.4u v1
  v3:i32 = isconst v1
  v4:i32 = icmp.ne v3, 0
  brif v4, b1, b2
b1:
  v5:i32 = mul v1, v1 nsw
  br b3(v5)
b2:
  v6:i64 = call @_Z8table_ofi %s0 (v2)
  v7:i32 = trunc v6
  br b3(v7)
b3(v8:i32):
  v9:i64 = ext.4u v8
  ret v9
}
```

And after, the answer is no:

```rust hl_lines="6"
func @_Z7unknowni %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = ext.4u v1
  v3:i32 = icmp.ne 0:i32, 0:i32
  brif v3, b1, b2
b1:
  v4:i32 = mul v1, v1 nsw
  br b3(v4)
b2:
  v5:i64 = call @_Z8table_ofi %s0 (v2)
  v6:i32 = trunc v5
  br b3(v6)
b3(v7:i32):
  v8:i64 = ext.4u v7
  ret v8
}
```

The multiplication can't be reached any more, and `simplify` removes it right after.

## Notes

`__builtin_object_size` works the same way, with the [`objsize`](../vir/instructions/memory.md#objsize) instruction. Here the pass also looks for memory from `malloc` and the like, and for an address that's one of two objects. If it finds nothing, the size is unknown: -1, or 0 when the smallest size was asked for.

## When it runs

It runs at every level, and for every architecture. At `-O0` nothing is inlined, so there `__builtin_constant_p` of a parameter is always 0.

It can't be turned off, because no processor has an instruction for the question.

## Source

The pass is in [`src/vir/pass/constant-questions.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/constant-questions.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/constant-questions`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/constant-questions).
