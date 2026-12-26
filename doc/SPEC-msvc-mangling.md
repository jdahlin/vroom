# Microsoft x64 C++ mangling: implemented rules

This is a working specification of the rules that v++ implements in
`src/frontend/cplusplus/sema2/lower/microsoft-mangling.cpp` and
`microsoft-types.cpp`, not a complete Microsoft ABI.
`--target=x86_64-pc-windows-msvc -c` writes objects with these names; an entity
that has no name here is an error with its reason, never another ABI's name.
The reference is clang 23's `x86_64-pc-windows-msvc` target, and MSVC 19.52
(`cl /std:c++20`) where the two were compared. The tests in
`src/test/cxx/mangle-ms/` (`vtest cxx-mangle-unit`) have clang's symbols;
`src/test/cxx/target/msvc-refused.cpp` (`vtest cxx-target`) has what is refused.

Microsoft's [decorated names documentation](https://learn.microsoft.com/en-us/cpp/build/reference/decorated-names?view=msvc-170)
describes the information encoded and how to inspect a decorated symbol, but
not a full grammar. LLVM's [Visual C++ compatibility talk](https://llvm.org/devmtg/2013-11/slides/Kleckner-ClangVisualC%2B%2B.pdf)
illustrates basic names; the [Clang Microsoft mangler source](https://clang.llvm.org/doxygen/MicrosoftMangle_8cpp_source.html)
is an implementation reference. The exact byte rules below are the subset
measured against MSVC; they are not claimed to be a Microsoft-published ABI
specification. Target, compiler version, extensions and calling convention
matter. Unsupported productions must be refused rather than guessed.

## [msvc.name] Names and back-references

A C-linkage function or variable uses the identifier, and so do the functions
of the global namespace that Microsoft's run-time library calls: `main`,
`wmain`, `WinMain`, `wWinMain` and `DllMain` (`entry-points.cpp`). For a
supported C++ entity, write `?`, its unqualified name, its enclosing scopes
from inner to outer, and a final `@`. A new identifier is followed by `@` and
is entered in a ten-entry name table. A repeat is its single-digit index
without a trailing `@`. Constructor, destructor and operator names use the
special codes below rather than an identifier; enclosing scope names still
enter the table. The name table is shared with named types in the signature.
An unnamed namespace is `?A0x` and eight hexadecimal digits, a hash of the main
file's path; an unnamed type is `<unnamed-type-NAME>` after what it names or
declares, else numbered. The scope of an entity of a block is `?`, the block's
number, `?`, and the function's whole name. A function's own block is 1 (the
body of a function-try-block is 2, in the block of the `try`); the
others count from 2 in the order they begin, with those of `if`, `for`, `while`
and `switch` statements that declare nothing counted too (an instantiation's
blocks have its template's numbers). A template's name is `?$`, the name and
the arguments ([msvc.template]) with tables of their own, and enters the outer
table as a whole. `basics.cpp`, `c-linkage.cpp`, `classes.cpp`,
`nested-classes.cpp` and `block-scope.cpp` check these names.

A name of 4096 bytes or more is `??@`, its MD5 digest and `@`.

The guard of a static local variable is `?$TSS`, its number among the
function's static variables from 0, `@`, the variable's scopes and `@4HA`.
clang, and v++ with it, counts every static variable; cl counts those that have
a guard, so that a constant-initialized one before a guarded one gives them
different names (doc/UPSTREAM-BUGS.md).

The `thread_local` variables of a function that code initializes or destroys
have a bit each of one guard, from bit 0 in the order of their declarations; a
constant-initialized one has none. The guard has the scopes of the first of
them. Where other units share it, it is `??__J`, the scopes, `@5` and the number
of the block, as in `?`number`?`; else it is internal, `?$S`, its number from 1,
the scopes and `@4IA`, with another for each 32. More than 32 in a shared
function are refused, as by clang (cl takes 31).

## [msvc.initializer] Initialization and destruction of variables

The function that initializes a variable is `??__E`, the one that runs its
destructor at exit `??__F`, then the variable's name with its scopes, or, of a
static data member, its whole symbol and `@@`, then `YAXXZ`. The first is
external when the variable is inline or a template's, the second always
internal. A temporary that a reference extends is `?$RT`, its number from 1,
`@` and the variable's symbol (cl: `$S` and a number of the unit, internal), and
its `??__F` has that symbol whole.

The addresses of the initializers are in `.CRT$XCU`, a thread's in
`.CRT$XDU`, in the order of the definitions. Those with an `init_priority` are
where clang puts them: below 200 in `.CRT$XCA`, 200 to 399 in `.CRT$XCC`, 400 in
`.CRT$XCL`, else `.CRT$XCT`, with the priority as five digits but for 200 and
400. That of an inline variable or a
template's has a section of its own, associative with the variable, and no
guard: the linker drops it with the variable where another object's is kept.
`/include:` in `.drectve` keeps the variable though nothing refers to it, and
`/include:__dyn_tls_init` the function that walks `.CRT$XDU`. `??__F` is given
to `atexit`, a thread's to `__tlregdtor`. A use of a `thread_local` variable
that code may initialize, or another unit's, first calls
`__dyn_tls_on_demand_init` if the thread's `__tls_guard` is 0.
`initializers.cpp` and `target/msvc-initializers.cpp` check this.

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
be defined for the class-key to be known; a specialization that is not
instantiated has its template's. `classes.cpp`, `nested-classes.cpp` and
`enums.cpp` cover type uses, return types, variables and name reuse.

## [msvc.cv] Indirection and cv-qualifiers

The four cv combinations none, const, volatile, const volatile are `A`, `B`,
`C`, `D` respectively. A pointer to an object starts with `P`, `Q`, `R`, `S`
respectively for its own cv, then `E`, the pointee's cv code and pointee type.
Lvalue and rvalue references start `AE` and `$$QE`, then the referred type's
cv code and type. Nested pointers apply the same rule recursively. `__restrict` of a pointer is `I` after
the `E`; of a member function or a reference it is refused by the analysis.
`indirection.cpp`, `pointers.cpp` and `qualifiers.cpp`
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
share this table with the enclosing signature. A nested function type is
written with its parameters as declared, an array as an array and a pointer
with its own cv-qualifiers; our types do not keep that ([dcl.fct]/5), so a
function type that the program writes so anywhere is refused in a name. See `variadic.cpp` and `function-pointers.cpp`.

## [msvc.object] Variables

A namespace variable's storage code is `3`; private, protected and public
static members use `0`, `1`, `2`. Follow it with the type and cv code. A
pointer object has `E` and its pointee's cv after the type. This does not
cover non-static fields or the Microsoft object model. See
`fundamental.cpp`, `pointers.cpp` and `qualifiers.cpp`.

## [msvc.template] Template arguments

A type is written as such (`$$C` before a cv-qualified one, `$$A6` for a
function type, `$$B` for an array). A value begins with `$`; where the
parameter's type is deduced, `M` and the type follow:

| Value | Code |
|---|---|
| integer, enumerator, null pointer | `0` and the number, signed in 64 bits |
| `float`, `double`, `_Float16`, `__bf16` | `A`, `B`, `V`, `W` and the bits as a number |
| address of an object or function | `1?` and its name and type |
| pointer to data member | `0` and the offset; null is -1, or 0 with a virtual table pointer |
| pointer to member function | `1?` and the function; `H?`, the function and an adjustment under multiple inheritance |
| class object | `2` (a union `7`), its class, its elements in order, `@`; an array `3`, the element type, each element and `@`, `@` |
| empty pack | `$S`; of types or templates `$$V`; between two packs `$$Z` |

A class template is its class key and name, an alias template `$$Y` and its
name. A template parameter object is `??__N`, its value and `@`, also as the
argument of a reference (`$1`). The address of a subobject, and a pointer to a virtual member function or
to a member of a class with virtual bases, are refused. See
`template-values.cpp`, `template-parameters.cpp` and `declarations.cpp`.

The object of `__uuidof(X)` is `_GUID_` and the GUID in lower case, `_` for `-`: an undecorated symbol, one for each
GUID in the program. As a template argument it is a variable of that name and of the type `const __s_GUID`:
`$1?_GUID_00000000_0000_0000_c000_000000000046@@3U__s_GUID@@B`, with back references as in any other name.

## [msvc.special] Special and operator names

Constructors use `?0`, ordinary destructors `?1` after the initial `?`.
Deleting destructors, vftables, RTTI, and thunks: [msvc.table].
The operator table below is checked by `operators.cpp` and
`operators-more.cpp`; the harness requires a fixture for every implemented
operator code.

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

## [msvc.throw] Thrown types

`_CxxThrowException` is given `_TI`, whose name is the number of types a handler may
catch the exception as, `C` and `V` when a thrown pointer points to a const or
volatile object, and the type; it has those two bits, the destructor and `_CTA`, the
list of the types, of the same number and type. A type `_CT` is named by its
descriptor `??_R0`, the constructor that copies it (none when it is trivial), its
size and where it is in the object: nothing at 0, else its offset, and of a
virtual base three numbers. The types are, in this order: the type, its
unambiguous public bases, each followed by its own, and `PEAX` of an object
pointer. A copy constructor that has other parameters with defaults or an
ellipsis is called by the closure `??_O`, a member function `QEAAX` of a
reference to the class. All are image-relative and shared between objects.

`throw nullptr` is catchable as `$$T` and `PEAX`, as clang's; cl has only
`PEAX`. The copy of a class with both a `const &` and a `volatile &` copy constructor
is not named, as clang's; cl names the first.
`asm-shape/x64-msvc-exceptions.cpp` checks this.

## [msvc.table] Tables, thunks and type information

`C` is a class's qualified name ([msvc.name], ending in `@`), `N` a number
([msvc.template]); a negative field that is an unsigned 32-bit word is written
as that word (`-4` is `PPPPPPPM@`).  Checked against cl.exe 19.52's objects on
random hierarchies; `vftables.cpp`, `vtordisp-thunks.cpp` and
`type-information.cpp`.

| Symbol | What it names |
|---|---|
| `??_7` C `6B` path `@` | a virtual function table; its symbol is 8 bytes into the data, after the address of `??_R4` |
| `??_8` C `7B` path `@` | a virtual base table |
| `??_E` C ... | the destructor a virtual function table holds, `(this, unsigned flags)` |
| `??_D` C ... | the destructor of a complete object with virtual bases |
| `??_9` C `$B` N `A` convention | the function a pointer to a virtual member function holds: it calls entry N (bytes) of the table, whatever its type: two functions of C may have entry N, each of its own table |
| `??_R0` type `@8` | a type's descriptor, the `std::type_info` object |
| `??_R1` within, vbptr, entry, flags, C `8` | a base class descriptor: three words and a number |
| `??_R2` C `8`, `??_R3` C `8` | the array of a hierarchy's base classes, and the hierarchy |
| `??_R4` C `6B` path `@` | the complete object locator of the table with the same path |

The path is the bases that tell the tables of one class apart, each a class
name with back-references.

A thunk has its function's name, with these in place of the access and `this`
letters (private, protected, public):

| Letters | Adjustment of `this` |
|---|---|
| `G`, `O`, `W` N | less N |
| `$0`, `$2`, `$4` D N | less the vtordisp at D, then less N |
| `$R0`, `$R2`, `$R4` P E D N | the same, then by entry E of the vbtable whose pointer is P bytes before, then N added |

A thunk that adjusts the result (a covariant one) is public and has the type
of the function it stands for.  cl leaves out the vtordisp in the table entry a
covariant override adds, which gives a wrong `this` during construction
(doc/UPSTREAM-BUGS.md, M2); v++, as clang, has it.  Two more differences have no
effect: cl adjusts by a constant (`$4`) in some entries where v++ and clang go by
the vbtable (`$R4`), and `??_R1`'s bits for private inheritance (1, 4, 8) are
sometimes missing in cl's for a base that is ambiguous, to which no cast goes.
