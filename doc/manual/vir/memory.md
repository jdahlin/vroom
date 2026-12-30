# Memory and pointers

Memory in VIR is a set of separate objects: the slots of a function, the variables behind symbols, and everything else, such as the heap. A pointer belongs to an object, and that's what lets a pass know that two accesses can't meet.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vir-memory.svg"
</figure>

The [memory instructions](instructions/memory.md) are few: `load`, `store`, `memcpy`, and `memset`, and the [atomic operations](instructions/atomics.md). Each access must stay inside a live object. Outside, the behavior is undefined.

## Which pointer may access what

A pointer is based on the object it came from, and may access only that one:

| Pointer | Based on |
|---|---|
| `$0`, `$0+8` | The slot |
| `@table`, `@table+8` | The symbol's variable |
| `ptradd p, i` | The same as `p` |
| `select`, or a block parameter | What any of the choices is based on |
| Any other: a parameter, a loaded pointer, a call's result, `i2p` | Any exposed object |

Take this function. The address of `$0` is used only to store and load, so nobody outside knows the address:

```rust
extern @other
sig %s = () -> none
sig %r = (int) -> int
func @keeps_seven %r {
  slot $0 size 4 align 4
b0:
  v0:ptr = param 0.0
  store.4 $0, 7:i32 align 4
  store.4 v0, 8:i32 align 4
  call @other %s ()
  v1:i32 = load.4u $0 align 4
  v2:i64 = ext.4s v1
  ret v2
}
```

Neither the store through `v0` nor the call can reach the slot. A pass may replace the load with 7.

### Exposed slots

A slot is exposed once its address gets out: if you store it, pass it to a call, return it, or convert it to a number with `p2i`. From then on, a call or a pointer from somewhere else can access it. You don't expose a slot by loading, storing, or copying through its address, by moving or comparing the address, or by passing it to a block that does only those things.

Symbols are always exposed.

### Addresses as numbers

[`p2i`](instructions/conversions.md#p2i) turns a pointer into a number, and [`i2p`](instructions/conversions.md#i2p) turns it back. The new pointer may access any exposed object. If the number is a pointer's address without a change, you get the same pointer back, with the same object.

A pass must not replace one pointer with another because they compare equal. The end of one array and the start of the next can have the same address, but the two pointers belong to different objects.

## Null

Address 0 is an ordinary address in VIR, unless the function has the flag `nullinvalid`. The [`null-checks`](../passes/null-checks.md) pass assumes more. It takes an access within 4096 bytes of address 0 to stop the program. [`-fno-delete-null-pointer-checks`](../options/null-pointer-checks.md) turns it off, for code that has memory there.

## Alignment

`align N` on an access promises that the address is a multiple of `N`. Without it, any address is fine.

## Alias tags

In C and C++, an `int` and a `float` can't share the same memory. The builder writes that down as a number after `tag`:

```rust
store.4 vp, va align 4 tag 3
v1:f32 = load.4 vq align 4 tag 7
```

Two accesses with different tags never use the same bytes. Two with the same tag may, and so may any access without a tag, which is the same as tag 0. The numbers mean nothing beyond that. With [`-fno-strict-aliasing`](../options/strict-aliasing.md), there are no tags.

## Volatile

An access marked `volatile` happens exactly once, with the width it says, and in order with the other volatile accesses. No pass removes, merges, or moves it past another one.

## Threads

The [atomic operations](instructions/atomics.md) are the only way for two threads to use the same memory at the same time. All of them are sequentially consistent, which is the strictest order that C++ has: every thread sees them happen in the same order. A weaker order in the source is kept only as a hint for plain atomic loads and stores, which can then use a cheaper machine instruction.

## Slots that share space

Two variables that are never in use at the same time can get the same place in the frame. They're still different objects in VIR. A pass must not move an access to one past an access to the other, and can't assume that their addresses differ.
