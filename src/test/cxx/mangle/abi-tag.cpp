/* [abi:mangle.abi-tag]: implicit tags, from the type a function returns or a
   variable has, and a namespace's abi_tag, which clang accepts and does not write */
struct __attribute__((abi_tag("T"))) S {
};
S f() { return S(); }
S g;
// MANGLE: _Z1fB1Tv
// MANGLE: _Z1gB1T
namespace n
{
inline namespace __attribute__((abi_tag("cxx11"))) v
{
void h() {}
int var;
S k() { return S(); }
} // namespace v
} // namespace n
// MANGLE: _ZN1n1v1hEv
// MANGLE: _ZN1n1v3varE
// MANGLE: _ZN1n1v1kB1TEv

/* the return type's tag is left out where the name has it already: a
   parameter's, the enclosing class's, a template specialization's return
   type */
struct __attribute__((abi_tag("U"))) U {
    U get();
};
U pass(U) { return U(); }
U U::get() { return U(); }
template <class X> U make() { return U(); }
template U make<int>();
// MANGLE: _Z4pass1UB1U
// MANGLE: _ZN1UB1U3getEv
// MANGLE: _Z4makeIiE1UB1Uv
