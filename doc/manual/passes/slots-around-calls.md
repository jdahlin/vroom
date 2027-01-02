# `slots-around-calls`

`slots-around-calls` keeps a variable in registers although its address is passed to a function that's seldom called. It copies the variable to memory before such a call, and back after it.

## Example

```cpp
struct Numbers {
  int *end, *room;
};

[[gnu::noinline]] static void grow(Numbers &n) {
  n.end = new int[64];
  n.room = n.end + 64;
}

void squares(Numbers n, int count) {
  Numbers out{n.end, n.room};
  for (int i = 0; i < count; i++) {
    if (out.end == out.room) [[unlikely]]
      grow(out);
    *out.end++ = i * i;
  }
}
```

Compiled with `-O2`, the function looks like this in VIR before `slots-around-calls` runs:

```rust hl_lines="12 14 20-21 29 31"
func @_Z7squares7Numbersi %s0 {
  slot $0 size 16 align 8 hint 0
  slot $1 size 16 align 8 hint 80
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  store.8 $0, v0 align 8
  store.8 $0+8, v1 align 8
  v3:i32 = trunc v2
  v4:ptr = load.8 $0 align 8 tag 9
  store.8 $1, v4 align 8 tag 9
  v5:ptr = load.8 $0+8 align 8 tag 9
  store.8 $1+8, v5 align 8 tag 9
  br b1(0)
b1(v6:i32):
  v7:i32 = icmp.slt v6, v3
  brif v7, b2, b5
b2:
  v8:ptr = load.8 $1 align 8 tag 9
  v9:ptr = load.8 $1+8 align 8 tag 9
  v10:i32 = icmp.eq v8, v9
  brif v10, b3, b4 unlikely
b3 cold:
  call @_ZL4growR7Numbers %s1 ($1:ptr)
  br b4
b4:
  v11:i32 = mul v6, v6 nsw
  v12:ptr = load.8 $1 align 8 tag 9
  v13:ptr = ptradd v12, 4
  store.8 $1, v13 align 8 tag 9
  store.4 v12, v11 align 4 tag 3
  v14:i32 = add v6, 1 nsw
  br b1(v14) finite
b5:
  ret
}
```

And after:

```rust hl_lines="4 13 15 21-22 26-29 31-34 38 40"
func @_Z7squares7Numbersi %s0 {
  slot $0 size 16 align 8 hint 0
  slot $1 size 16 align 8 hint 80
  slot $2 size 16 align 8
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  store.8 $0, v0 align 8
  store.8 $0+8, v1 align 8
  v3:i32 = trunc v2
  v4:ptr = load.8 $0 align 8 tag 9
  store.8 $2, v4 align 8 tag 9
  v5:ptr = load.8 $0+8 align 8 tag 9
  store.8 $2+8, v5 align 8 tag 9
  br b1(0)
b1(v6:i32):
  v7:i32 = icmp.slt v6, v3
  brif v7, b2, b5
b2:
  v8:ptr = load.8 $2 align 8 tag 9
  v9:ptr = load.8 $2+8 align 8 tag 9
  v10:i32 = icmp.eq v8, v9
  brif v10, b3, b4 unlikely
b3 cold:
  v11:ptr = load.8 $2
  store.8 $1, v11
  v12:ptr = load.8 $2+8
  store.8 $1+8, v12
  call @_ZL4growR7Numbers %s1 ($1:ptr)
  v13:ptr = load.8 $1
  store.8 $2, v13
  v14:ptr = load.8 $1+8
  store.8 $2+8, v14
  br b4
b4:
  v15:i32 = mul v6, v6 nsw
  v16:ptr = load.8 $2 align 8 tag 9
  v17:ptr = ptradd v16, 4
  store.8 $2, v17 align 8 tag 9
  store.4 v16, v15 align 4 tag 3
  v18:i32 = add v6, 1 nsw
  br b1(v18) finite
b5:
  ret
}
```

## Notes

The usual case is `push_back` in a loop: only the call that makes the vector larger needs the vector in memory.

`v++` has to see the body of the called function, which can't keep the address: it can't store it, return it, or pass it to a function that `v++` can't see. The variable can have up to 64 bytes. The pass leaves it alone if the copies around the calls would run about as often as the loads and stores they replace.

The copy is a slot of its own, `$2` here. The next pass, [`promote`](promote.md), turns it into values.

## When it runs

It runs at `-O1`, `-Og`, `-O2`, `-O3` and `-Ofast`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-slots-around-calls`.

## Source

The pass is in [`src/vir/pass/slots-around-calls.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/slots-around-calls.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/slots-around-calls`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/slots-around-calls).
