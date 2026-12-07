// RUN: %clang_cc1 -std=c++26 -fsyntax-only -Wno-vla-cxx-extension -verify %s
// [ext:clang_vla] a variable length array as a type trait's argument, at
// namespace scope too: the answer for an array with a bound, except the
// traits clang rejects one in or answers false for.

struct B {};
struct D : B {};

int g = 4; // expected-note 0+ {{}}
static_assert(__is_trivially_copyable(int[g]));
static_assert(__array_rank(int[g]) == 1);
static_assert(!__builtin_is_cpp_trivially_relocatable(int[g]));

void f(int n) // expected-note 0+ {{}}
{
    static_assert(__is_array(int[n]));
    static_assert(__is_trivially_destructible(B[n]));
    static_assert(!__is_literal(int[n]));
    static_assert(!__is_base_of(B[n], D[n]));
    static_assert(__is_bounded_array(int[n])); // expected-error {{variable length arrays are not supported in '__is_bounded_array'}} expected-error {{static assertion failed}}
    static_assert(__builtin_is_implicit_lifetime(int[n])); // expected-error {{variable length arrays are not supported in '__builtin_is_implicit_lifetime'}}
    static_assert(!__is_layout_compatible(int[n], int[2])); // expected-error {{variable length arrays are not supported in '__is_layout_compatible'}}
    static_assert(!__builtin_is_virtual_base_of(B[n], D)); // expected-error {{variable length arrays are not supported in '__builtin_is_virtual_base_of'}}
    static_assert(!__is_pointer_interconvertible_base_of(B, D[n])); // expected-error {{variable length arrays are not supported in '__is_pointer_interconvertible_base_of'}}
}
