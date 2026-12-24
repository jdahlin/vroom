# Microsoft x64 class layout

`src/frontend/cplusplus/abi/microsoft/layout.cpp` lays out classes for the MSVC target, for the default analysis only
(`-fsema2` has its own layout code); `-fcxx-dump=microsoft-layout-claims` prints its results.  Laid out: scalars,
arrays, unions, non-virtual bases, virtual functions, bit-fields, `#pragma pack`, `alignas` and member pointers.  Refused:
virtual bases and some shapes with empty bases or empty members.  `[[msvc::no_unique_address]]` has no effect yet.  A
class whose rules are not implemented is refused, never laid out by the Itanium algorithm.

Microsoft's [x64 ABI conventions](https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions) describe scalars,
arrays, aggregates, unions and padding.  Everything C++ adds is observed compiler behaviour: the assertions in
`src/test/cxx/layout-ms/` were compiled with MSVC 19.52 and with clang 23 for `x86_64-pc-windows-msvc`.
