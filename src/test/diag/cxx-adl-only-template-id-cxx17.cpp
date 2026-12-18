/* diag-flags: -x c++ -std=c++17 */
/* diag-differs: vcc's wording */
// Before C++20 an undeclared name before < in a call with arguments is a
// template-name for argument-dependent lookup, an extension (clang's
// -Wc++20-extensions).
namespace N {
struct A {};
template <class T> int f(T);
}
int x = f<N::A>(N::A());
