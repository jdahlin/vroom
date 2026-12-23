/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* cxx-run-requires: os!=windows */
/* sema2: [ext:clang_predefined_names]: __PRETTY_FUNCTION__ writes a
   specialization as the typedef-name its own template's preferred_name
   names, not as one of that spelling elsewhere */
extern "C" int puts(const char *);
namespace a {
template <class T> struct A;
using name = A<int>;
template <class T> struct __attribute__((preferred_name(name))) A {};
}
namespace b {
template <class T> struct B {};
using name = B<int>;
}
template <class T> struct C;
namespace other { using c_int = C<int>; }
template <class T> struct __attribute__((preferred_name(other::c_int))) C {};
namespace d {
template <class T> struct D;
typedef D<int> D_int; typedef D<char> D_char;
template <class T> struct [[clang::preferred_name(D_int), clang::preferred_name(D_char)]] D { void m() { puts(__PRETTY_FUNCTION__); } };
template <class T> struct E { };
}
/* (no attribute's: a name of its own) */
struct preferred_name {
    preferred_name(int) {}
};
namespace e {
template <class T> struct S {};
using foo = S<int>;
struct preferred_name {
    preferred_name(foo) {}
};
}
template <class T> void f() { puts(__PRETTY_FUNCTION__); }
/* (instantiated: clang gives an uninstantiated one the name by how it was
   written, which sema2 does not) */
int main() { b::B<int> v1; a::A<int> v2; C<int> v3; d::D<int> v4; d::D<char> v5; d::D<long> v6; a::A<a::A<int>> v7; e::S<int> v8; f<b::B<int>>(); f<a::A<int>>(); f<C<int>>(); f<d::D<int>>(); f<d::D<char>>(); f<d::D<long>>(); d::D<char>{}.m(); f<d::D<int>*>(); f<a::A<a::A<int>>>(); f<e::S<int>>(); }
