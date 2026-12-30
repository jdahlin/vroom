# `joined-loads`

`joined-loads` removes a load when every way to it has just loaded or stored the same memory. The value comes along in a register.

## Example

```cpp
struct Task {
  Task *next;
  int state;
  Task *(*run)();
};
Task *current;

void schedule() {
  while (current) {
    if (current->state)
      current = current->next;
    else
      current = current->run();
  }
}
```

Compiled with `-O2`, the function looks like this in VIR before `joined-loads` runs:

```rust hl_lines="20 24-26"
func @_Z8schedulev %s0 {
b0:
  v0:ptr = load.8 @current align 8 tag 9
  v1:i32 = icmp.ne v0, 0x0
  brif v1, b2, b1
b1:
  br b9
b2:
  br b3(v0)
b3(v2:ptr):
  v3:ptr = ptradd v2, 8
  v4:i32 = load.4u v3 align 8 tag 3
  v5:i32 = icmp.ne v4, 0
  brif v5, b5, b4
b4:
  v6:ptr = ptradd v2, 16
  v7:ptr = load.8 v6 align 8 tag 9
  v8:ptr = call v7 %s1 ()
  store.8 @current, v8 align 8 tag 9
  br b6
b5:
  v9:ptr = load.8 v2 align 8 tag 9
  store.8 @current, v9 align 8 tag 9
  br b6
b6:
  v10:ptr = load.8 @current align 8 tag 9
  v11:i32 = icmp.ne v10, 0x0
  brif v11, b7, b8
b7:
  br b3(v10)
b8:
  br b9
b9:
  ret
}
```

And after:

```rust hl_lines="20 24-25"
func @_Z8schedulev %s0 {
b0:
  v0:ptr = load.8 @current align 8 tag 9
  v1:i32 = icmp.ne v0, 0x0
  brif v1, b2, b1
b1:
  br b9
b2:
  br b3(v0)
b3(v2:ptr):
  v3:ptr = ptradd v2, 8
  v4:i32 = load.4u v3 align 8 tag 3
  v5:i32 = icmp.ne v4, 0
  brif v5, b5, b4
b4:
  v6:ptr = ptradd v2, 16
  v7:ptr = load.8 v6 align 8 tag 9
  v8:ptr = call v7 %s1 ()
  store.8 @current, v8 align 8 tag 9
  br b6(v8)
b5:
  v9:ptr = load.8 v2 align 8 tag 9
  store.8 @current, v9 align 8 tag 9
  br b6(v9)
b6(v10:ptr):
  v11:i32 = icmp.ne v10, 0x0
  brif v11, b7, b8
b7:
  br b3(v10)
b8:
  br b9
b9:
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-joined-loads`.

## Source

The pass is in [`src/vir/pass/joined-loads.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/joined-loads.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/joined-loads`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/joined-loads).
