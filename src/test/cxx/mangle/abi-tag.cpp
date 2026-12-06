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
