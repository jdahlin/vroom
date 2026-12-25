/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:clang_predefined_names]: __PRETTY_FUNCTION__ names a class template's
// parameters as its definition does, one without a name by its place; and a
// function whose name is in parentheses
extern "C" int puts(const char *);
template <class, class> class V;
template <class T, class A> class V { public: void swap(V &) { puts(__PRETTY_FUNCTION__); } };
template <class T, class A> class Z;
template <class U, class B> class Z { public: void swap(Z &) { puts(__PRETTY_FUNCTION__); } };
template <class T, int> class W { public: void swap(W &) { puts(__PRETTY_FUNCTION__); } };
template <class, class...> class Y { public: void swap(Y &) { puts(__PRETTY_FUNCTION__); } };
template <class T> struct Out {
    template <template <class> class> struct In {
        void f(In *, Out *) { puts(__PRETTY_FUNCTION__); }
    };
};
template <class A> struct L {};
static void (paren)(int *p, char) { puts(__PRETTY_FUNCTION__); }
struct M { int *(member)(int) const { puts(__PRETTY_FUNCTION__); return 0; } };
int main()
{
    V<int, char> v; v.swap(v);
    Z<int, char> z; z.swap(z);
    W<int, 3> w; w.swap(w);
    Y<int, char> y; y.swap(y);
    Out<int>::In<L>().f(0, 0);
    paren(0, 1);
    M().member(1);
}
