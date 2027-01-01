# Warnings

A warning points at code that's allowed but is probably a mistake. The name in brackets at the end is the warning's name:

```console
parse.cpp:3:7: warning: unused variable 'limit' [-Wunused-variable]
```

Use it to turn the warning on (`-Wunused-variable`) or off (`-Wno-unused-variable`). `-Wall` turns on a set that suits most code, `-Wextra` adds more, and `-w` silences everything. If two options disagree, the later one wins.

To make warnings stop the build, see [Warnings as errors](options/werror.md).

## What `v++` doesn't find

This page lists the warnings that `v++` gives. It accepts the names of all of clang's warnings, but most of those do nothing yet.

C++ lacks some of the most useful ones. `v++` says nothing there about a missing `return`, a variable without a value, `=` in a condition, or an unused function. In both languages, it lacks `-Wsign-compare`, `-Wshadow`, `-Wconversion`, `-Wunused-parameter`, and `-Wimplicit-fallthrough`. A clean build with `v++ -Wall -Wextra` therefore tells you less than one with clang or GCC, so compile with one of those now and then.

## Read the tables

The last two columns say when you get the warning in C and in C++:

| Entry | Meaning |
| --- | --- |
| on | always, unless you turn it off |
| error | it stops the build, unless you ask for less |
| `-Wall`, `-pedantic` | with that option |
| by name | only if you ask for this one |
| Windows | on, but only with Microsoft's rules: for Windows, or with `-fms-compatibility` |
| no | not in this language yet |
| empty | the mistake can't be made in this language, or is an ordinary error |

## Numbers

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wconstant-conversion`](warnings/constant-conversion.md) | a constant too large for its type | on | on |
| [`-Wbitfield-constant-conversion`](warnings/bitfield-constant-conversion.md) | a constant too large for a bit-field | on | no |
| [`-Wimplicit-const-int-float-conversion`](warnings/implicit-const-int-float-conversion.md) | an integer constant that a `float` rounds | no | on |
| [`-Wliteral-conversion`](warnings/literal-conversion.md) | a constant with decimals stored in an integer | on | on |
| [`-Wliteral-range`](warnings/literal-range.md) | a floating-point constant too large or too small for its type | on | on |
| [`-Wimplicitly-unsigned-literal`](warnings/implicitly-unsigned-literal.md) | a decimal constant too large for a signed type | no | on |
| [`-Winteger-overflow`](warnings/integer-overflow.md) | arithmetic on constants that overflows | on | on |
| [`-Wdivision-by-zero`](warnings/division-by-zero.md) | dividing by the constant zero | on | on |
| [`-Wshift-count-overflow`](warnings/shift-count-overflow.md) | shifting by more bits than the type has, or by a negative number | on | on |
| [`-Wmultichar`](warnings/multichar.md) | `'ab'` instead of `"ab"` | on | on |
| [`-Wenum-too-large`](warnings/enum-too-large.md) | values that no integer type can hold together | no | on |
| [`-Wc++11-narrowing`](warnings/cpp11-narrowing.md) | a value in braces that may not fit |  | error |

## Conditions

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wparentheses`](warnings/parentheses.md) | `=` where you probably meant `==` | on | no |
| [`-Wtautological-compare`](warnings/tautological-compare.md) | a comparison that's always true or always false | on | no |
| [`-Wtautological-constant-out-of-range-compare`](warnings/tautological-constant-out-of-range-compare.md) | comparing with a number that the type can't hold | on | no |
| [`-Wtautological-pointer-compare`](warnings/tautological-pointer-compare.md) | testing an address that's never null | on | no |
| [`-Wconstant-logical-operand`](warnings/constant-logical-operand.md) | `&&` where you probably meant `&` | on | no |
| [`-Wswitch`](warnings/switch.md) | a `switch` over an enumeration that leaves out a value | on | no |
| [`-Wself-assign`](warnings/self-assign.md) | `a = a` | `-Wall` | no |
| [`-Wassume`](warnings/assume.md) | `[[assume]]` with a call or another side effect |  | on |

## Unused code and results

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wunused-variable`](warnings/unused-variable.md) | a variable that you never use | `-Wall` | `-Wall` |
| [`-Wunused-but-set-variable`](warnings/unused-but-set-variable.md) | a variable that you assign to and never read | `-Wall` | no |
| [`-Wunused-const-variable`](warnings/unused-const-variable.md) | a `static const` that nothing uses | `-Wall` | no |
| [`-Wunused-function`](warnings/unused-function.md) | a `static` function that nothing calls | `-Wall` | no |
| [`-Wunneeded-internal-declaration`](warnings/unneeded-internal-declaration.md) | a `static` function that's mentioned but never runs | `-Wall` | no |
| [`-Wunused-local-typedef`](warnings/unused-local-typedef.md) | a `typedef` in a function that nothing uses | `-Wall` | no |
| [`-Wunused-macros`](warnings/unused-macros.md) | a macro in the source file that nothing uses | by name | by name |
| [`-Wunused-value`](warnings/unused-value.md) | an expression that computes something and throws it away | on | on |
| [`-Wunused-comparison`](warnings/unused-comparison.md) | `a == b;` where you probably meant `a = b;` | on | on |
| [`-Wunused-result`](warnings/unused-result.md) | ignoring what a `[[nodiscard]]` function returns | on | on |
| [`-Wunevaluated-expression`](warnings/unevaluated-expression.md) | `noexcept(i++)` and the like | no | on |
| [`-Wundefined-internal`](warnings/undefined-internal.md) | using a `static` function without a body | no | on |
| [`-Wundefined-inline`](warnings/undefined-inline.md) | using an `inline` function without a body | no | on |
| [`-Wmissing-declarations`](warnings/missing-declarations.md) | a type followed by a semicolon and no name | no | on |

## Memory and pointers

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wuninitialized`](warnings/uninitialized.md) | reading a variable that has no value | `-Wall` | `-Wall` |
| [`-Wsometimes-uninitialized`](warnings/sometimes-uninitialized.md) | reading a variable that has no value on some paths | `-Wall` | `-Wall` |
| [`-Wconditional-uninitialized`](warnings/conditional-uninitialized.md) | reading a variable that may have no value | by name | by name |
| [`-Wuninitialized-const-pointer`](warnings/uninitialized-const-pointer.md) | passing a variable without a value by `const` pointer or reference | `-Wall` | `-Wall` |
| [`-Wreturn-stack-address`](warnings/return-stack-address.md) | a pointer or reference to something that's gone after the `return` | on | on |
| [`-Wdangling`](warnings/dangling.md) | keeping the address of an object that's destroyed at once |  | on |
| [`-Waddress-of-temporary`](warnings/address-of-temporary.md) | `&` on an object without a name |  | error |
| [`-Wmissing-include`](warnings/missing-include.md) | a name of `-stdlib=vroom` whose header isn't included (an error) |  | on |
| [`-Wlambda-escape`](warnings/lambda-escape.md) | storing a lambda that captures by reference |  | by name |
| [`-Warray-bounds`](warnings/array-bounds.md) | a constant index past the end of an array | on | no |
| [`-Wnonnull`](warnings/nonnull.md) | passing null to a parameter that can't be null | on | on |
| [`-Wdelete-incomplete`](warnings/delete-incomplete.md) | `delete` on `void *` or a class that's only declared |  | on |
| [`-Wincompatible-pointer-types`](warnings/incompatible-pointer-types.md) | using a pointer to one type as a pointer to another | error |  |
| [`-Wincompatible-function-pointer-types`](warnings/incompatible-function-pointer-types.md) | a callback with the wrong parameters | error |  |
| [`-Wincompatible-pointer-types-discards-qualifiers`](warnings/incompatible-pointer-types-discards-qualifiers.md) | passing `const` data to something that may change it | on |  |
| [`-Wint-conversion`](warnings/int-conversion.md) | an integer where a pointer belongs, or the reverse | error |  |
| [`-Wconditional-type-mismatch`](warnings/conditional-type-mismatch.md) | `c ? pointer : integer` | on |  |
| [`-Wpointer-to-int-cast`](warnings/pointer-to-int-cast.md) | a cast that cuts a pointer in half | on |  |
| [`-Wint-to-pointer-cast`](warnings/int-to-pointer-cast.md) | a cast from an `int` to a pointer | on | no |
| [`-Wpointer-sign`](warnings/pointer-sign.md) | `int *` where `unsigned *` is expected | on |  |
| [`-Wvoid-ptr-dereference`](warnings/void-ptr-dereference.md) | `*p` when `p` is a `void *` | on |  |
| [`-Wwritable-strings`](warnings/writable-strings.md) | a string literal without `const` | no | on |
| [`-Wnull-conversion`](warnings/null-conversion.md) | `nullptr` converted to `bool` |  | on |
| [`-Wnullability`](warnings/nullability.md) | `_Nonnull` written twice | no | on |
| [`-Wnon-power-of-two-alignment`](warnings/non-power-of-two-alignment.md) | asking an allocator for an alignment like 3 | no | on |

## Threads

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wthread-safety`](warnings/thread-safety.md) | reading or writing data without holding its lock |  | by name |
| [`-Watomic-memory-ordering`](warnings/atomic-memory-ordering.md) | an atomic read with an order for writes, or the reverse | no | on |

## Printing text

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wformat`](warnings/format.md) | a `printf` format that doesn't fit its arguments | on | on |
| [`-Wformat-security`](warnings/format-security.md) | `printf(text)` | on | on |

## Functions

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wreturn-type`](warnings/return-type.md) | a function that can end without a `return` | on | on |
| [`-Wimplicit-function-declaration`](warnings/implicit-function-declaration.md) | calling a function that C hasn't seen | error |  |
| [`-Wimplicit-int`](warnings/implicit-int.md) | a C declaration that leaves out the type | error |  |
| [`-Wreturn-mismatch`](warnings/return-mismatch.md) | an empty `return` in a function that returns something | error |  |
| [`-Wdeprecated-non-prototype`](warnings/deprecated-non-prototype.md) | a function in the style from before 1989 | on |  |
| [`-Wvisibility`](warnings/visibility.md) | a structure whose name is first used as a parameter | on |  |
| [`-Winvalid-noreturn`](warnings/invalid-noreturn.md) | a `noreturn` function that can return | on | on |
| [`-Wmain`](warnings/main.md) | a `main` with parameters that nobody passes | no | on |
| [`-Wattribute-warning`](warnings/attribute-warning.md) | calling a function that its author warns about | on | on |
| [`-Wuser-defined-warnings`](warnings/user-defined-warnings.md) | a condition that a function's author checks | no | on |

## Classes and templates

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wdefaulted-function-deleted`](warnings/defaulted-function-deleted.md) | asking for a default function that can't exist |  | on |
| [`-Wambiguous-reversed-operator`](warnings/ambiguous-reversed-operator.md) | an `operator==` that isn't `const` |  | on |
| [`-Wrewrite-not-bool`](warnings/rewrite-not-bool.md) | an `operator==` that doesn't return `bool` |  | on |
| [`-Wextra-qualification`](warnings/extra-qualification.md) | `void net::open()` inside `namespace net` |  | on |
| [`-Wredeclared-class-member`](warnings/redeclared-class-member.md) | the same nested class declared twice |  | on |
| [`-Wduplicate-decl-specifier`](warnings/duplicate-decl-specifier.md) | `const const int` | no | on |
| [`-Wmissing-exception-spec`](warnings/missing-exception-spec.md) | a second declaration without the first one's `noexcept` |  | on |
| [`-Wimplicit-exception-spec-mismatch`](warnings/implicit-exception-spec-mismatch.md) | an `operator delete` without `noexcept` |  | on |
| [`-Winline-new-delete`](warnings/inline-new-delete.md) | an `operator new` that's `inline` |  | on |
| [`-Wmissing-constinit`](warnings/missing-constinit.md) | a variable that's `constinit` in the header only |  | on |
| [`-Winvalid-constexpr`](warnings/invalid-constexpr.md) | a `constexpr` function that always calls an ordinary one |  | error |
| [`-Winvalid-specialization`](warnings/invalid-specialization.md) | specializing a template that forbids it |  | error |
| [`-Wexplicit-specialization-storage-class`](warnings/explicit-specialization-storage-class.md) | a word that has no effect there |  | on |
| [`-Wstatic-inline-explicit-instantiation`](warnings/static-inline-explicit-instantiation.md) | `inline template void f<int>();` |  | on |
| [`-Winjected-class-name`](warnings/injected-class-name.md) | `typename A::A` |  | on |
| [`-Wdtor-name`](warnings/dtor-name.md) | calling a destructor through a name from somewhere else |  | on |
| [`-Wfriend-enum`](warnings/friend-enum.md) | `friend enum E;` |  | on |
| [`-Wunsupported-friend`](warnings/unsupported-friend.md) | a friend inside a class that depends on a template parameter |  | on |
| [`-Wglobal-constructors`](warnings/global-constructors.md) | a global object that needs a constructor |  | by name |
| [`-Wexit-time-destructors`](warnings/exit-time-destructors.md) | an object whose destructor runs after `main` |  | by name |
| [`-Wold-style-cast`](warnings/old-style-cast.md) | `(int)x` in C++ |  | by name |

## Initial values

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wexcess-initializers`](warnings/excess-initializers.md) | more values than the array or structure has room for | on |  |
| [`-Wbraced-scalar-init`](warnings/braced-scalar-init.md) | `{{1}, {2}}` for two plain numbers | no | on |
| [`-Wreorder-init-list`](warnings/reorder-init-list.md) | `.b = 1, .a = 2` when `a` comes first |  | on |
| [`-Winitializer-overrides`](warnings/initializer-overrides.md) | the same member named twice | no | on |
| [`-Wc99-designator`](warnings/c99-designator.md) | `[2] = x` and other forms that only C has |  | on |

## Older and newer language

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wdeprecated-declarations`](warnings/deprecated-declarations.md) | using a function or type that its author wants to remove | on | on |
| [`-Wdeprecated-volatile`](warnings/deprecated-volatile.md) | using the value of an assignment to a `volatile` variable |  | on |
| [`-Wauto-storage-class`](warnings/auto-storage-class.md) | `auto int x` |  | on |
| [`-Wdeprecated-type`](warnings/deprecated-type.md) | the old name of `_BitInt` | on |  |
| [`-Wsync-fetch-and-nand-semantics-changed`](warnings/sync-fetch-and-nand-semantics-changed.md) | a function that did something else in old versions of GCC | on | no |
| [`-Wc++17-extensions`](warnings/cpp17-extensions.md) | a feature from a later C++ than `-std` names |  | on |
| [`-Wc++14-binary-literal`](warnings/cpp14-binary-literal.md) | `0b101` before C++14 |  | `-pedantic` |
| [`-Wdelimited-escape-sequence-extension`](warnings/delimited-escape-sequence-extension.md) | `"\x{41}"` before C++23 | `-pedantic` | `-pedantic` |
| [`-Wc23-extensions`](warnings/c23-extensions.md) | a feature from a later C than `-std` names | `-pedantic` | no |
| [`-Wpre-c23-compat`](warnings/pre-c23-compat.md) | a feature that an older standard lacks | by name | by name |

## Extensions

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wgnu-conditional-omitted-operand`](warnings/gnu-conditional-omitted-operand.md) | `a ?: b` | `-pedantic` | no |
| [`-Wgnu-statement-expression`](warnings/gnu-statement-expression.md) | `({ ... })`, a block used as a value | `-pedantic` | no |
| [`-Wgnu-label-as-value`](warnings/gnu-label-as-value.md) | `&&label` and `goto *p` | `-pedantic` | no |
| [`-Wgnu-pointer-arith`](warnings/gnu-pointer-arith.md) | adding to a `void *` | `-pedantic` |  |
| [`-Wgnu-empty-struct`](warnings/gnu-empty-struct.md) | a structure without members | `-pedantic` | no |
| [`-Wzero-length-array`](warnings/zero-length-array.md) | `int data[0]` | `-pedantic` | no |
| [`-Wgnu-compound-literal-initializer`](warnings/gnu-compound-literal-initializer.md) | an array copied from `(int[]){...}` | `-pedantic` |  |
| [`-Wlanguage-extension-token`](warnings/language-extension-token.md) | `typeof` before C23, and `asm` | `-pedantic` | no |
| [`-Wextra-semi`](warnings/extra-semi.md) | a `;` after a function | `-pedantic` | no |
| [`-Wvariadic-macros`](warnings/variadic-macros.md) | `#define LOG(args...)` | `-pedantic` | `-pedantic` |
| [`-Wvla-cxx-extension`](warnings/vla-cxx-extension.md) | `int a[n]` in C++ | no | on |
| [`-Wgnu-folding-constant`](warnings/gnu-folding-constant.md) | an array size that only looks constant | no | on |
| [`-Wmicrosoft-goto`](warnings/microsoft-goto.md) | a `goto` that skips a variable's first value | no | Windows |
| [`-Wmicrosoft-template`](warnings/microsoft-template.md) | a name from a base class that depends on the template |  | Windows |
| [`-Wmicrosoft-redeclare-static`](warnings/microsoft-redeclare-static.md) | `static` on the second declaration only | no | Windows, `-pedantic` |
| [`-Winconsistent-dllimport`](warnings/inconsistent-dllimport.md) | a second declaration without `dllimport` | no | Windows |
| [`-Wmathematical-notation-identifier-extension`](warnings/mathematical-notation-identifier-extension.md) | a name with a character such as ∂ | no | on |
| [`-Wempty-decomposition`](warnings/empty-decomposition.md) | `auto [] = x;` |  | on |
| [`-Wcxx-attribute-extension`](warnings/cxx-attribute-extension.md) | an attribute on a `using` declaration |  | on |
| [`-Wnested-anon-types`](warnings/nested-anon-types.md) | a structure without a name in a union without a name | no | `-pedantic` |
| [`-Wanonymous-pack-parens`](warnings/anonymous-pack-parens.md) | `T (&...)` without a name |  | on |

## Preprocessor and text

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-W#warnings`](warnings/warnings.md) | `#warning` and `#pragma message` | on | on |
| [`-Wmacro-redefined`](warnings/macro-redefined.md) | a macro that gets a new value without `#undef` | on | on |
| [`-Wundef`](warnings/undef.md) | a misspelled or missing macro in `#if` | by name | by name |
| [`-Wexpansion-to-defined`](warnings/expansion-to-defined.md) | a macro that contains `defined` | on | on |
| [`-Wextra-tokens`](warnings/extra-tokens.md) | `#endif NAME` | on | on |
| [`-Wkeyword-macro`](warnings/keyword-macro.md) | `#define private public` | no | `-pedantic` |
| [`-Winvalid-pp-token`](warnings/invalid-pp-token.md) | a quote without its partner | on | on |
| [`-Wunknown-escape-sequence`](warnings/unknown-escape-sequence.md) | a backslash before a letter that has no meaning | on | on |
| [`-Winvalid-source-encoding`](warnings/invalid-source-encoding.md) | a source file saved in another encoding | no | on |
| [`-Wreserved-user-defined-literal`](warnings/reserved-user-defined-literal.md) | a macro right after a text |  | error |
| [`-Wunknown-pragmas`](warnings/unknown-pragmas.md) | a `#pragma` that `v++` doesn't know | no | `-Wall` |
| [`-Wignored-pragmas`](warnings/ignored-pragmas.md) | a known `#pragma` that's written wrong | on | on |
| [`-Wunknown-attributes`](warnings/unknown-attributes.md) | an attribute that `v++` doesn't know | on | WebAssembly |
| [`-Wignored-attributes`](warnings/ignored-attributes.md) | an attribute that can't apply there | on | on |
| [`-Wignored-qualifiers`](warnings/ignored-qualifiers.md) | `_Atomic` on a union without a name | no | on |
| [`-Wunderlying-atomic-qualifier-ignored`](warnings/underlying-atomic-qualifier-ignored.md) | `enum E : _Atomic(int)` |  | error |
| [`-Welaborated-enum-class`](warnings/elaborated-enum-class.md) | `enum class E e;` |  | error |
| [`-Welaborated-enum-base`](warnings/elaborated-enum-base.md) | `enum E : int e;` | error |  |
| [`-Wpsabi`](warnings/psabi.md) | a large vector as an argument on x86-64 | on | no |

## Command line

| Warning | What it finds | C | C++ |
| --- | --- | --- | --- |
| [`-Wunknown-warning-option`](warnings/unknown-warning-option.md) | a `-W` name that `v++` doesn't know | on | on |
| [`-Wunused-command-line-argument`](options/unused-arguments.md) | an option that has no effect | on | on |
| [`-Wframe-larger-than`](options/frame-size.md) | a function that uses much of the stack | by name | by name |

## Names that share a page

Some warnings are so close to another one that they're described together:

| Warning | Described with |
| --- | --- |
| `-W#pragma-messages` | [`-W#warnings`](warnings/warnings.md) |
| `-Wc++11-extensions` | [`-Wc++17-extensions`](warnings/cpp17-extensions.md) |
| `-Wc++23-extensions` | [`-Wc++17-extensions`](warnings/cpp17-extensions.md) |
| `-Wc++26-extensions` | [`-Wc++17-extensions`](warnings/cpp17-extensions.md) |
| `-Wc2y-extensions` | [`-Wc23-extensions`](warnings/c23-extensions.md) |
| `-Wformat-extra-args` | [`-Wformat`](warnings/format.md) |
| `-Wformat-insufficient-args` | [`-Wformat`](warnings/format.md) |
| `-Wformat-invalid-specifier` | [`-Wformat`](warnings/format.md) |
| `-Wfour-char-constants` | [`-Wmultichar`](warnings/multichar.md) |
| `-Wgnu-statement-expression-from-macro-expansion` | [`-Wgnu-statement-expression`](warnings/gnu-statement-expression.md) |
| `-Wignored-optimization-argument` | [`-Wunused-command-line-argument`](options/unused-arguments.md) |
| `-Wint-to-void-pointer-cast` | [`-Wint-to-pointer-cast`](warnings/int-to-pointer-cast.md) |
| `-Winvalid-utf8` | [`-Winvalid-source-encoding`](warnings/invalid-source-encoding.md) |
| `-Wmany-braces-around-scalar-init` | [`-Wbraced-scalar-init`](warnings/braced-scalar-init.md) |
| `-Wpointer-arith` | [`-Wgnu-pointer-arith`](warnings/gnu-pointer-arith.md) |
| `-Wpointer-to-enum-cast` | [`-Wpointer-to-int-cast`](warnings/pointer-to-int-cast.md) |
| `-Wpragmas` | [`-Wignored-pragmas`](warnings/ignored-pragmas.md) |
| `-Wpre-c++17-compat-pedantic` | [`-Wpre-c23-compat`](warnings/pre-c23-compat.md) |
| `-Wpre-c++23-compat` | [`-Wpre-c23-compat`](warnings/pre-c23-compat.md) |
| `-Wshift-count-negative` | [`-Wshift-count-overflow`](warnings/shift-count-overflow.md) |
| `-Wsingle-bit-bitfield-constant-conversion` | [`-Wbitfield-constant-conversion`](warnings/bitfield-constant-conversion.md) |
| `-Wthread-safety-analysis` | [`-Wthread-safety`](warnings/thread-safety.md) |
| `-Wvoid-pointer-to-enum-cast` | [`-Wpointer-to-int-cast`](warnings/pointer-to-int-cast.md) |
| `-Wvoid-pointer-to-int-cast` | [`-Wpointer-to-int-cast`](warnings/pointer-to-int-cast.md) |
