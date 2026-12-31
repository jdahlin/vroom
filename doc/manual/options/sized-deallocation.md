# Size passed to `delete`: `-fno-sized-deallocation`

When you delete an object, the compiler usually knows its size. `v++` passes that to `operator delete`, which saves some allocators the work of looking it up.

```cpp
struct Node { int value[8]; };

void drop(Node *node) { delete node; }
```

This is the function at `-O2` in [VIR](../vir/index.md), the form in which `v++` optimizes. The second argument is the size, 32 bytes:

```rust hl_lines="7"
func @_Z4dropP4Node %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = icmp.eq v0, 0x0
  brif v1, b2, b1
b1:
  call @_ZdlPvm %s1 (v0, 32:i64) allocation
  br b2
b2:
  ret
}
```

With `-fno-sized-deallocation`, `delete` calls the version that only gets the address:

```rust hl_lines="7"
func @_Z4dropP4Node %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = icmp.eq v0, 0x0
  brif v1, b2, b1
b1:
  call @_ZdlPv %s0 (v0) allocation
  br b2
b2:
  ret
}
```

Use it when you replace `operator delete` and have only the version without a size, or when the program has to run with a C++ library from before C++14.
