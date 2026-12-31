# Atomic operations

Atomic operations work on memory that other threads use at the same time. Each one happens as a whole, and all threads agree on the order. No pass removes them or puts two together.

In the examples, `va` and `vb` are `i32`, `vm` is an `i64`, and `vp` is a pointer.

The width, 1, 2, 4, or 8 bytes, is after the name. A smaller value is extended with zeros. They take `align` and `volatile`, as [`load`](memory.md#load) does.

## aload

```text
RESULT = aload.WIDTH ADDRESS
```

Reads a value. `relaxed` says that the source doesn't need an order with other accesses. Passes treat it like any other atomic load, but the machine instruction can be cheaper.

```rust
v1:i32 = aload.4 vp align 4
```

## astore

```text
astore.WIDTH ADDRESS, VALUE
```

Writes a value. It can have `relaxed`, or `release` for the order of `std::memory_order_release`.

```rust
astore.4 vp, va align 4 release
```

## axchg

```text
RESULT = axchg.WIDTH ADDRESS, VALUE
```

Writes a value and gives the old one.

```rust
v1:i64 = axchg.8 vp, vm
```

## axadd

```text
RESULT = axadd.WIDTH ADDRESS, VALUE
```

Adds to the value in memory and gives the old one. This is `fetch_add`.

```rust
v1:i64 = axadd.8 vp, 1
```

## acas

```text
RESULT = acas.WIDTH ADDRESS, EXPECTED, NEW
```

Compares the value in memory with `EXPECTED`, and writes `NEW` if they're equal. The result is the old value in both cases, so you compare it with `EXPECTED` to see whether it worked.

```rust
v1:i32 = acas.4 vp, va, vb
v2:i32 = icmp.eq v1, va
```

## afence

```text
afence
```

A full barrier: no access moves past it, and all threads see it in the same order. This is `std::atomic_thread_fence`.

```rust
afence
```
