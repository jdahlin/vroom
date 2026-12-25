# Microsoft x64 class layout

`src/frontend/cplusplus/sema2/context/microsoft-layout.cpp` lays out classes for the MSVC target; the fixtures of
`src/test/cxx/layout-ms/` and `layout-ms-random/` assert its results (`vtest cxx-target`).  MSVC is the reference: what clang does
otherwise is below.  Refused are a class with virtual bases of 4 GB and some places of `[[msvc::no_unique_address]]` members.

A class is laid out once as if it had no pointer of its own, then what lies behind one is moved:

- The bases that are not virtual, those with a leading vfptr first, then the members.  An own vfptr goes to the front.
- An own vbptr goes behind the last base that is not virtual, where no such base has one; the first that has shares its.
- The virtual bases, in the order they are constructed, behind the members, each at its own alignment.
- A vtordisp, 4 bytes right before a virtual base, where the class overrides one of its virtual functions and declares a
  constructor or destructor, or where a base had one for it.  `#pragma vtordisp(0)` gives none, `(2)` one to each virtual base
  with a virtual function.
- `#pragma pack` limits the alignment of members, bases and both pointers, never what `alignas` or `__declspec(align)` requires.
- `__declspec(empty_bases)`: an empty base lies at 0 and takes no room, an own vbptr goes behind the furthest base, and no byte
  is put between such a class and an empty base before it.
- The standard's `[[no_unique_address]]` does nothing.

## `[[msvc::no_unique_address]]`

It matters on a member whose class is empty (another is placed as without it), and never takes room from what follows, but
behind a bit-field:

- The member lies where the class's first member that is no bit-field does; where there is none before it, at the end.
- One whose class (or a base of it) an earlier such member has goes past everything placed.
- Behind a bit-field, of the class or a base, one placed at the end takes its byte.
- A class of only such members at 0, without bases, takes no bytes as a base.

Refused, as cl.exe's rule is not known: one whose class is also that of another subobject (a base, a member without the
attribute, or in one), one aligned to more than 1, an ordinary member that needs padding right after one at the end (cl.exe
puts later members into that padding), and a class of only such members beside other bases.

## Where clang differs from cl.exe

Checked on 12,300 classes in random hierarchies and 1,400 with such members (2026-12-25); without the two attributes and
the first row clang 23 has cl.exe's layout.

| Class | cl.exe 19.52, v++ | clang 23 |
|---|---|---|
| a member of a class with `__declspec(align(N))` below its own alignment, under `#pragma pack` | packed | keeps its alignment |
| `struct S : A { [[msvc::no_unique_address]] E e; }` | `e` behind the base, size 8 | `e` at 0, size 4 |
| `struct S { int b; [[msvc::no_unique_address]] E m, n; }` | `n` at 4, size 8 | `n` at 1, size 4 |
| `struct __declspec(empty_bases) S : V, E, virtual A {}`, `V` with a vfptr | `V` at 0 | the vbptr at 0, `V` at 8 |

Microsoft's [x64 ABI conventions](https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions) describe scalars,
arrays, aggregates, unions and padding.  Everything C++ adds is observed compiler behaviour: the assertions in
`src/test/cxx/layout-ms/` were compiled with MSVC 19.52.
