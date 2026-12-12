# Microsoft x64 class layout: initial oracle

The Microsoft layout calculator handles ordinary records independently of the
semantic analyser's Itanium layout. `-fcxx-dump=microsoft-layout-claims`
reports its results for comparison. The MSVC target applies supported layouts
for syntax analysis, refusing classes with unimplemented rules. MSVC object
generation remains unsupported.

Microsoft's [x64 ABI conventions](https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions)
describe scalar storage and alignment, array alignment, aggregate member
alignment, union storage, and final padding. Packing options can change these
rules. `src/test/cxx/layout-ms/` checks ordinary uncompressed records, arrays, unions,
empty members, references and Microsoft scalar widths. Unsupported features
are refused. The assertions were
compiled with MSVC 19.52 and Clang 23 targeting `x86_64-pc-windows-msvc`.
Empty-class and C++-specific behavior here is an observed compiler result; it
is not a complete specification of C++ class layout.

Base classes, virtual inheritance, virtual function pointers, bit-fields,
packing, explicit alignment and potentially overlapping members need their own
oracles before a layout implementation can claim those cases. A layout
implementation must use Microsoft target scalar widths and must not silently
fall back to the Itanium algorithm for these cases.

The implementation rejects inheritance, virtual classes, bit-fields, explicit
alignment, packing, member pointers, unsupported scalar types, unknown array
bounds and potentially overlapping members. It checks size arithmetic for
overflow and bounds recursive layout. These cases are not allowed to fall
back to the Itanium algorithm.
