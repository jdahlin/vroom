/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.type.conv]/1: P::value_type::In{5}, whose members the parser does not know
template<class T> struct Pt { using value_type = T; T a, b; static constexpr bool ok = true; };
struct D { struct In { int v; }; In i; }; using P = Pt<D>;
template<class T> concept C = true;
template<class T> int f(T) requires C<T> && Pt<T>::ok { return 1; }
template<class T> int g(T) requires Pt<T>::ok { return 2; }
template<class T> requires Pt<T>::ok struct H { int v = 3; };
int main() { P p{P::value_type{D::In{3}}, {4}}; auto x = P::value_type::In{5}; auto l = [](auto) requires Pt<int>::ok { return 4; }; if (P::value_type::In{7}.v != 7) return 1;
 return f(1) + g(1) + H<int>().v + l(1) + x.v + p.a.i.v - 18; }
