# `loop-states`

`loop-states` makes two loops of one that keeps a flag. Each loop then knows what the flag is, and doesn't test it.

## Example

```cpp
int read_pairs(const int *from) {
  int sum = 0, kept = 0;
  bool has = false;
  for (;;) {
    int x = *from++;
    if (x < 0)
      continue;
    if (has) {
      sum += kept * x;
      if (sum > 1000)
        return sum;
    } else {
      kept = x;
    }
    has = !has;
  }
}
```

Compiled with `-O2`, the function looks like this in VIR before `loop-states` runs:

```rust hl_lines="4-5 13-14 21-25 30-31"
func @_Z10read_pairsPKi %s0 {
b0:
  v0:ptr = param 0.0
  br b1(v0, 0, 0, 0)
b1(v1:ptr, v2:i32, v3:i32, v4:i32):
  v5:ptr = ptradd v1, 4
  v6:i32 = load.4u v1 align 4 tag 3
  v7:i32 = icmp.slt v6, 0
  brif v7, b2, b3
b2:
  br b9(v2, v3, v4)
b3:
  v8:i32 = ext.1u v4
  brif v8, b4, b7
b4:
  v9:i32 = mul v3, v6 nsw
  v10:i32 = add v2, v9 nsw
  v11:i32 = icmp.sgt v10, 1000
  brif v11, b5, b6
b5:
  v12:i64 = ext.4u v10
  ret v12
b6:
  br b8(v10, v3)
b7:
  br b8(v2, v6)
b8(v13:i32, v14:i32):
  v15:i32 = icmp.eq v8, 0
  br b9(v13, v14, v15)
b9(v16:i32, v17:i32, v18:i32):
  br b1(v5, v16, v17, v18)
}
```

And after:

```rust hl_lines="4-18 26-27 38-42"
func @_Z10read_pairsPKi %s0 {
b0:
  v0:ptr = param 0.0
  br b1(v0, 0, 0)
b1(v1:ptr, v2:i32, v3:i32):
  v4:ptr = ptradd v1, 4
  v5:i32 = load.4u v1 align 4 tag 3
  v6:i32 = icmp.slt v5, 0
  brif v6, b11, b2
b2:
  v7:i32 = ext.1u 0:i32
  br b3
b3:
  br b4(v2, v5)
b4(v8:i32, v9:i32):
  v10:i32 = icmp.eq v7, 0
  br b5(v4, v8, v9)
b5(v11:ptr, v12:i32, v13:i32):
  v14:ptr = ptradd v11, 4
  v15:i32 = load.4u v11 align 4 tag 3
  v16:i32 = icmp.slt v15, 0
  brif v16, b6, b7
b6:
  br b5(v14, v12, v13)
b7:
  v17:i32 = ext.1u 1:i32
  br b8
b8:
  v18:i32 = mul v13, v15 nsw
  v19:i32 = add v12, v18 nsw
  v20:i32 = icmp.sgt v19, 1000
  brif v20, b12, b9
b9:
  br b10(v19, v13)
b10(v21:i32, v22:i32):
  v23:i32 = icmp.eq v17, 0
  br b1(v14, v21, v22)
b11:
  br b1(v4, v2, v3)
b12:
  v24:i64 = ext.4u v19
  ret v24
}
```

## Notes

Each round has to keep the flag, or set it to one of two numbers. The loop can't contain a call, and can't have more than 48 instructions, because the copy makes the program larger.

## When it runs

It runs at `-O2`, `-O3` and `-Ofast`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-loop-states`.

## Source

The pass is in [`src/vir/pass/loop-states.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/loop-states.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/loop-states`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/loop-states).
