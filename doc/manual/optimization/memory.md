# Variables and memory

Reading memory is slow compared to arithmetic. Much of what the optimizer does is to keep values in registers, and to leave out loads and stores that nobody needs.

## Variables become values

```cpp
int max(int a, int b) {
  int r;
  if (a > b)
    r = a;
  else
    r = b;
  return r;
}
```

At `-O0`, `a`, `b`, and `r` each have a place on the stack, where a debugger can find and change them. With `-O2`, none does, and the `if` is a `select`, which picks one of two values without a branch. This is the function in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust
func @_Z3maxii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = icmp.sgt v2, v3
  v5:i32 = select v4, v2, v3
  v6:i64 = ext.4u v5
  ret v6
}
```

The [`promote`](../passes/promote.md) pass takes the variables out of memory, and [`if-conversion`](../passes/if-conversion.md) removes the branch.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/if-conversion.svg"
</figure>

The members of a small structure are treated like separate variables. A `point` with `x` and `y` that never leaves the function doesn't exist in the machine code.

## What keeps a variable in memory

A variable stays in memory if its address goes to code that the compiler can't see. Here, `read` might keep the pointer, so `n` has to be loaded again after each later call:

```cpp
void read(int *);
void work();

int after() {
  int n;
  read(&n);
  work();
  return n;
}
```

If `work` can't change `n`, copy it first: `int count = n;`. The copy can be in a register. A `volatile` variable is always read and written exactly as often as you wrote.

## Two pointers to the same place

When you store through one pointer, a value that you loaded through another may have changed. The compiler has to load it again, unless it knows that the two can't meet. It knows in these cases:

- The pointers have different types, such as `int *` and `float *`. C and C++ don't let those refer to the same object. [`-fno-strict-aliasing`](../options/strict-aliasing.md) is for code that breaks this rule.
- One belongs to a local variable whose address nobody else has.
- Both have the same start and different offsets.
- You promised it with `__restrict`.

`char *` and `std::byte *` may point to anything, so a loop that writes through one often has to reload everything else.

## Checks for null

After `p->size`, `p` can't be null, because the program would have crashed. A later `if (p == nullptr)` is removed. In code where address 0 is ordinary memory, use [`-fno-delete-null-pointer-checks`](../options/null-pointer-checks.md).
