/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.ics.list]/6: the elements are converted, by a function that returns an lvalue too, not the array
typedef decltype(sizeof 0) sz;
struct Q { int v; Q(int i) : v(i) {} Q(const Q&) = default; };
struct L { Q q{4}; operator const Q&() const { return q; } }; struct L2 { Q q{4}; operator Q&() { return q; } }; struct L3 { operator Q() const { return 4; } };
template<class T, sz N> constexpr sz a1(T(&&a)[N]) { return N; }
template<class T, sz N> constexpr sz a2(const T(&a)[N]) { return N; }
template<class T> int il(T(&&)[2]) { return 2; }
int nt(Q(&&)[2]) { return 2; }
int main() { L l; L2 l2; L3 l3; return int(nt({l, l}) + a1<Q>({l, l}) + a2<Q>({l, l}) + a1<Q>({l2, l2}) + a1<Q>({l3, l3}) + il<Q>({l, l}) + a1<Q>({l3, 2})) - 14; }
