/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:clang_predefined_names]: a partial specialization's own name is printed with the arguments it writes
extern "C" int puts(const char *);
template <class, class> struct F;
template <class Q, class R> struct F<R *, Q> {
    void z(F) { puts(__PRETTY_FUNCTION__); }
    struct N { void y(const F &, N *) { puts(__PRETTY_FUNCTION__); } };
};
template <class T, int N> struct G;
template <class T> struct G<const T, 3> { void z(G &) { puts(__PRETTY_FUNCTION__); } };
template <class T> struct G<F<T *, G<T, 1>>, 3> { void z(G &) { puts(__PRETTY_FUNCTION__); } };
int main()
{
    F<int *, char> f;
    f.z(f);
    F<int *, char>::N n;
    n.y(f, &n);
    G<const int, 3> h;
    h.z(h);
    G<F<int *, G<int, 1>>, 3> g;
    g.z(g);
}
