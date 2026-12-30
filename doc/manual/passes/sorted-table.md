# `sorted-table`

`sorted-table` turns a loop that searches a sorted constant table into a binary search without branches.

## Example

```c
static const unsigned short limits[20] = {
    3,   7,   12,   20,   33,   54,   88,    143,   232,   376,
    609, 986, 1596, 2583, 4180, 6764, 10945, 30000, 60000, 65535};

unsigned bucket(unsigned v) {
  unsigned i;
  for (i = 0; i < 20; i++)
    if (v <= limits[i])
      break;
  return i;
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `sorted-table` runs:

```rust hl_lines="5 17-18"
func @bucket %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  br b1(0)
b1(v2:i32):
  v3:i32 = icmp.uge v2, 20
  brif v3, b4, b2
b2:
  v4:i64 = ext.4u v2
  v5:i64 = mul v4, 2
  v6:ptr = ptradd @limits, v5
  v7:i32 = load.2u v6 align 2 tag 2
  v8:i32 = icmp.ugt v1, v7
  brif v8, b3, b4
b3:
  v9:i32 = add v2, 1
  br b1(v9) finite
b4:
  v10:i64 = ext.4u v2
  ret v10
}
```

And after:

```rust hl_lines="5-45 57"
func @bucket %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = add 0, 9
  v3:i64 = mul v2, 2
  v4:ptr = ptradd @limits, v3
  v5:i32 = load.2u v4 align 2 tag 2
  v6:i32 = icmp.ugt v1, v5
  v7:i64 = add 0, 10
  v8:i64 = select v6, v7, 0
  v9:i64 = add v8, 4
  v10:i64 = mul v9, 2
  v11:ptr = ptradd @limits, v10
  v12:i32 = load.2u v11 align 2 tag 2
  v13:i32 = icmp.ugt v1, v12
  v14:i64 = add v8, 5
  v15:i64 = select v13, v14, v8
  v16:i64 = add v15, 1
  v17:i64 = mul v16, 2
  v18:ptr = ptradd @limits, v17
  v19:i32 = load.2u v18 align 2 tag 2
  v20:i32 = icmp.ugt v1, v19
  v21:i64 = add v15, 2
  v22:i64 = select v20, v21, v15
  v23:i64 = mul v22, 2
  v24:ptr = ptradd @limits, v23
  v25:i32 = load.2u v24 align 2 tag 2
  v26:i32 = icmp.ugt v1, v25
  v27:i64 = add v22, 1
  v28:i64 = select v26, v27, v22
  v29:i64 = mul v28, 2
  v30:ptr = ptradd @limits, v29
  v31:i32 = load.2u v30 align 2 tag 2
  v32:i32 = icmp.ugt v1, v31
  v33:i64 = add v28, 1
  v34:i64 = select v32, v33, v28
  v35:i64 = mul v34, 2
  v36:ptr = ptradd @limits, v35
  v37:i32 = load.2u v36 align 2 tag 2
  v38:i32 = icmp.ugt v1, v37
  v39:i64 = add v34, 1
  v40:i64 = select v38, v39, v34
  v41:i32 = trunc v40
  br b1(v41)
b1(v42:i32):
  v43:i32 = icmp.uge v42, 20
  brif v43, b4, b2
b2:
  v44:i64 = ext.4u v42
  v45:i64 = mul v44, 2
  v46:ptr = ptradd @limits, v45
  v47:i32 = load.2u v46 align 2 tag 2
  v48:i32 = icmp.ugt v1, v47
  brif v48, b3, b4
b3:
  trap
b4:
  v49:i64 = ext.4u v42
  ret v49
}
```

## Notes

The table has to be `const`, with its values in the source, so that the compiler can see that they're in order. The pass works for C. In C++, `v++` doesn't recognize such a table yet, and the loop stays.

## When it runs

It runs from `-O2`: at `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-sorted-tables`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/sorted-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/sorted-table.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/sorted-table`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/sorted-table).
