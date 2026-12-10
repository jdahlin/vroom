/* diag-flags: -x c++ -std=c++98 -pedantic-errors */
/* diag-differs: vcc's wording of the extension */
namespace n {
template<typename T> struct X {};
struct ::n::X<int> x1;
struct ::n::template X<int> x2;
}
