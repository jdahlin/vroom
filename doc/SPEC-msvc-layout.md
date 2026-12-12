# Microsoft x64 class layout: initial oracle

This is a test baseline, not an implemented class-layout algorithm. The
semantic analyser currently uses the Itanium layout and the MSVC target remains
unsupported.

Microsoft's [x64 ABI conventions](https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions)
describe scalar storage and alignment, array alignment, aggregate member
alignment, union storage, and final padding. Packing options can change these
rules. `src/test/cxx/layout-ms/plain.cpp` checks ordinary uncompressed records,
arrays, a union, empty members and Microsoft scalar widths. The assertions were
compiled with MSVC 19.52 and Clang 23 targeting `x86_64-pc-windows-msvc`.
Empty-class and C++-specific behavior here is an observed compiler result; it
is not a complete specification of C++ class layout.

Base classes, virtual inheritance, virtual function pointers, bit-fields,
packing, explicit alignment and potentially overlapping members need their own
oracles before a layout implementation can claim those cases. A layout
implementation must use Microsoft target scalar widths and must not silently
fall back to the Itanium algorithm for these cases.
