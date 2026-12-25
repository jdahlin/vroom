# Microsoft x64 C++ mangling: implemented rules

Status (2026-12-25): the mangler went with the first C++ analysis (last at commit `289b103f21`, where the paths below are),
and v++ makes no C++ code for the target until `sema2/` has one.

This is a working specification for the rules that were implemented in
`src/frontend/cplusplus/abi/microsoft/mangling.cpp`, not a complete Microsoft
ABI. `--target=x86_64-pc-windows-msvc -c` writes objects with these names; a name
the mangler refuses gets its Itanium name (`abi/names/names.cpp`), which cannot link
with cl's objects. The x64
reference is MSVC 19.52.37025 (`cl /std:c++20`) in the Windows VM; clang 23's
`x86_64-pc-windows-msvc` target is a second reference. The fixtures in
`src/test/cxx/mangle-ms/` record individual expected symbols;
`src/scripts/cxx-mangle-msvc.ps1` verifies them using cl and dumpbin, and
`vtest cxx-target` verifies clang and vcc's developer dump.

Microsoft's [decorated names documentation](https://learn.microsoft.com/en-us/cpp/build/reference/decorated-names?view=msvc-170)
describes the information encoded and how to inspect a decorated symbol, but
not a full grammar. LLVM's [Visual C++ compatibility talk](https://llvm.org/devmtg/2013-11/slides/Kleckner-ClangVisualC%2B%2B.pdf)
illustrates basic names; the [Clang Microsoft mangler source](https://clang.llvm.org/doxygen/MicrosoftMangle_8cpp_source.html)
is an implementation reference. The exact byte rules below are the subset
measured against MSVC; they are not claimed to be a Microsoft-published ABI
specification. Target, compiler version, extensions and calling convention
matter. Unsupported productions must be refused rather than guessed.

## [msvc.name] Names and back-references

A C-linkage function or variable and global `main` use the identifier. For a
supported C++ entity, write `?`, its unqualified name, its enclosing scopes
from inner to outer, and a final `@`. A new identifier is followed by `@` and
is entered in a ten-entry name table. A repeat is its single-digit index
without a trailing `@`. Constructor, destructor and operator names use the
special codes below rather than an identifier; enclosing scope names still
enter the table. The name table is shared with named types in the signature.
Named class and namespace scopes are supported. Local, anonymous and template
scopes are refused. `basics.cpp`, `c-linkage.cpp`, `classes.cpp`, `nested-classes.cpp` and
`special-members.cpp` check ordinary, C-linkage and repeated names.

## [msvc.fundamental] Fundamental types

| Type | Code | Type | Code |
|---|---|---|---|
| void | `X` | bool | `_N` |
| char | `D` | signed char | `C` |
| unsigned char | `E` | short | `F` |
| unsigned short | `G` | int | `H` |
| unsigned int | `I` | long | `J` |
| unsigned long | `K` | long long | `_J` |
| unsigned long long | `_K` | float | `M` |
| double | `N` | long double | `O` |
| wchar_t | `_W` | char16_t | `_S` |
| char32_t | `_U` | | |

These are type identities, not claims about their sizes. `fundamental-single.cpp` checks each row independently; `fundamental.cpp`
checks them in longer signatures; unsupported fundamental types do not acquire a code.

## [msvc.named] Class and enum types

A defined named class is `V`, a struct `U`, and a union `T`, followed by its
name and scopes under [msvc.name]. A named enum is `W4` followed by its name
and scopes, including fixed-underlying and opaque scoped enums. A class must
be defined for the class-key to be known; template specializations and local
or anonymous types are refused. `classes.cpp`, `nested-classes.cpp` and
`enums.cpp` cover type uses, return types, variables and name reuse.

## [msvc.cv] Indirection and cv-qualifiers

The four cv combinations none, const, volatile, const volatile are `A`, `B`,
`C`, `D` respectively. A pointer to an object starts with `P`, `Q`, `R`, `S`
respectively for its own cv, then `E`, the pointee's cv code and pointee type.
Lvalue and rvalue references start `AE` and `$$QE`, then the referred type's
cv code and type. Nested pointers apply the same rule recursively. The
current implementation accepts fundamental and supported named pointees and
limits recursion to 64. `indirection.cpp`, `pointers.cpp` and `qualifiers.cpp`
cover these cases.

An indirect function type uses pointer/reference prefix `P`/`A`/`$$Q`, then
`6A` and its result and parameter encoding, without the object-pointer `E`
and pointee cv code. Pointer cv may select `Q`, `R` or `S`. A nested
non-throwing function type ends `_E`; an ordinary function type ends `Z`.
`function-pointers.cpp` checks nested signatures, variadic and noexcept types.

## [msvc.function] Functions and parameters

Namespace-scope functions use `YA` before the return type. A member uses one
access/storage code, and non-static members then use `E`, optional `G`/`H`
for lvalue/rvalue ref qualification, and the member cv code. `A` gives the
calling convention. Access codes for private, protected, public are:

| Member kind | Private | Protected | Public |
|---|---|---|---|
| non-static | `A` | `I` | `Q` |
| static | `C` | `K` | `S` |
| virtual | `E` | `M` | `U` |

A class or enum return starts `?A` before its type. Constructors and ordinary
destructors write `@` instead of a return type. No parameters is `X`; otherwise
write parameter types and `@`, or `Z` in place of `@` for variadic functions.
The signature ends `Z`, except the nested noexcept case in [msvc.cv].
Parameter types with multi-byte encodings occupy a ten-entry type table;
repetitions use the digit of the earlier entry. Nested function signatures
share this table with the enclosing signature. See `members.cpp`,
`special-members.cpp`, `variadic.cpp` and `function-pointers.cpp`.

## [msvc.object] Variables

A namespace variable's storage code is `3`; private, protected and public
static members use `0`, `1`, `2`. Follow it with the type and cv code. A
pointer object has `E` and its pointee's cv after the type. This does not
cover local statics, non-static fields or the Microsoft object model. See
`fundamental.cpp`, `members.cpp`, `pointers.cpp` and `qualifiers.cpp`.

## [msvc.special] Special and operator names

Constructors use `?0`, ordinary destructors `?1` after the initial `?`.
Deleting destructors, vftables, RTTI, and thunks need separate productions.
The operator table below is checked by `operators.cpp` and
`operators-more.cpp`; the harness requires a fixture for every implemented
operator code; other operators and allocation functions are refused.

| Operator | Code | Operator | Code | Operator | Code |
|---|---|---|---|---|---|
| `[]` | `?A` | `()` | `?R` | `,` | `?Q` |
| `+` | `?H` | `-` | `?G` | `*` | `?D` |
| `/` | `?K` | `%` | `?L` | `&` | `?I` |
| `\|` | `?U` | `^` | `?T` | `~` | `?S` |
| `!` | `?7` | `==` | `?8` | `!=` | `?9` |
| `<` | `?M` | `>` | `?O` | `<=` | `?N` |
| `>=` | `?P` | `<<` | `?6` | `>>` | `?5` |
| `++` | `?E` | `--` | `?F` | `+=` | `?Y` |
| `-=` | `?Z` | `*=` | `?X` | `/=` | `?_0` |
| `%=` | `?_1` | `>>=` | `?_2` | `<<=` | `?_3` |
| `&=` | `?_4` | `\|=` | `?_5` | `^=` | `?_6` |

The initial `?` of the full symbol precedes these codes. Unary and binary
forms with the same operator token share the operator code; the function
signature distinguishes them.
