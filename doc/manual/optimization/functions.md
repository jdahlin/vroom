# Functions and calls

A call costs time: the arguments go to certain registers, the program jumps, and the called function sets up a stack frame. From `-O1` on, `v++` gets rid of many of them.

## Inlining

Inlining puts a copy of the function where the call was. Take these two:

```cpp
static int square(int x) { return x * x; }

int area(int side) { return square(side) + 1; }
```

With `-O2`, there's no call left, and no function `square`. This is `area` in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust
func @_Z4areai %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = mul v1, v1 nsw
  v3:i32 = add v2, 1 nsw
  v4:i64 = ext.4u v3
  ret v4
}
```

`v++` inlines a function if the copy is small. It estimates the size after optimization, with the arguments of this call. A constant argument that makes half of the function disappear counts in its favor. The limit is higher for a function that you marked `inline` and, with `-O3`, for calls in nested loops. It's much lower in code that seldom runs.

These are never inlined:

- a function from another file, unless you link with [`-flto`](../options/link-time-optimization.md)
- functions that call each other in a circle
- functions marked `__attribute__((noinline))`

`__attribute__((always_inline))` skips the estimate. [`-fno-inline`](../options/inlining.md) turns the rest off.

## Calls at the end

If the last thing a function does is to call another one, it doesn't need its own stack frame anymore:

```cpp
int step(int x);

int run(int x) { return step(x + 1); }
```

The call becomes a jump, and `step` returns straight to the caller of `run`:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/tail-call.svg"
</figure>

A recursive function that ends with a call to itself becomes a loop, so it doesn't use more stack the deeper it goes:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/tail-call-depth.svg"
</figure>

The jump isn't possible if something is left to do after the call, such as a destructor, or if the other function could still need this one's variables because you passed it their address.

If your program depends on this, don't leave it to the optimizer. At `-O0` it doesn't happen. `[[clang::musttail]]` on the `return` demands it at every level. To keep all callers visible in a debugger, use [`-fno-optimize-sibling-calls`](../options/sibling-calls.md).

## The stack frame

What's left of a function's variables after optimization needs space on the stack only if there are too few registers, or if their address is used. Two variables that are never in use at the same time share their space.

The code that sets up the frame moves to where it's needed. A function that returns early in the common case then doesn't pay for it.
