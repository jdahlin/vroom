/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.local]/1: in an explicit specialization the injected-class-name with
// arguments names the template, so `Typ<B>::type` is that specialization's
// member, a type, as a template argument too
enum K { A, B, C };
template <class T, int N> struct Stats { T v[N]; };
template <class T, int N, int M> struct Multi { T v[N * M]; };
namespace D {
template <K> struct Typ { using type = Stats<short, 3>; };
template <> struct Typ<B> { using type = Stats<short, 4>; };
template <> struct Typ<C> { using type = Multi<Typ<B>::type, 2, 3>; };
}
int main() { D::Typ<C>::type m; return sizeof(m) == 48 ? 0 : 1; }
