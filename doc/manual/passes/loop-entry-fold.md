# `loop-entry-fold`

`loop-entry-fold` goes past a loop whose test already fails on entry. Such a loop is what's left after another pass has written out all its rounds in front of it, or when it had none to begin with.

## Example

```cpp
template <class T> struct Owner { T *p = nullptr; ~Owner() { delete p; } };
template <class T> struct List {
  Owner<T> *data = nullptr;
  int size = 0;
  ~List() { clear(); }
  void clear() {
    for (int i = 0; i < size; i++)
      data[i].~Owner<T>();
    size = 0;
  }
};
int empty() {
  List<int> list;
  if (list.size)
    return 1;
  return 0;
}
```

Compiled with `-O2`, the function looks like this in VIR before `loop-entry-fold` runs:

```rust hl_lines="3-16 18-25"
func @_Z5emptyv %s0 personality @__gxx_personality_v0 {
b0:
  br b1(0)
b1(v0:i32):
  v1:i64 = ext.4s v0
  v2:i32 = icmp.slt v0, 0
  brif v2, b2, b7
b2:
  v3:i64 = mul v1, 8 nsw
  v4:ptr = ptradd 0x0, v3
  v5:ptr = load.8 v4 align 8 tag 9
  v6:i32 = icmp.eq v5, 0x0
  brif v6, b5, b3
b3:
  invoke @_ZdlPvm %s1 (v5, 4:i64) -> b4 unwind b6 allocation
b4:
  br b5
b5:
  v7:i32 = add v0, 1 nsw
  br b1(v7) finite
b6 cold lpad:
  v8:multi = landingpad catchall
  v9:ptr = proj v8, 0
  call @__clang_call_terminate %s2 (v9)
  trap
b7:
  ret 0:i64
}
```

And after:

```rust hl_lines="3-4"
func @_Z5emptyv %s0 personality @__gxx_personality_v0 {
b0:
  v0:i64 = ext.4s 0:i32
  v1:i32 = icmp.slt 0:i32, 0:i32
  br b1
b1:
  ret 0:i64
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-loop-entry-fold`.

## Source

The pass is in [`src/vir/pass/unroll-branches.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unroll-branches.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
