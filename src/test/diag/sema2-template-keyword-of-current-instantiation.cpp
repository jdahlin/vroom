/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.names]/4: a member template of the current instantiation, found in a
   dependent base, is named with `template`; of a cast to a class that is no
   template's the member is found at the definition */
template <class T> struct Base { template <class U> int get(int i) { return i; } };
struct Known { template <class U> int get(int i) { return i; } };
struct Data { int get; };
struct Nothing {};
template <class T> struct D : Base<T> {
    int a() { return this->get<int>(1); }
    int b() { return (*this).get<int>(1); }
    int c(D &d) { return d.get<int>(1); }
    template <class U> int d(U &u) { return static_cast<D &>(u).get<int>(1); }
    struct Later;
    int e(Later &l) { return l.get<int>(1); }
    template <class U> int f(U &u) { return static_cast<Later &>(u).get<int>(1); }
    struct Later : Base<T> {};
};
template <class T> int g(T &t) { return reinterpret_cast<Data &>(t).get<int>(1); }
template <class T> int h(T &t) { return reinterpret_cast<Nothing &>(t).get<int>(1); }
template <class T> int ok(T &t) { return reinterpret_cast<Known &>(t).get<int>(1) + static_cast<Known &>(t).get<int>(1); }
struct Fwd;
template <class T> int fw(T &t) { return static_cast<Fwd &>(t).get<int>(1); }
template <class T> struct Outer { struct In { template <class U> int get(int); }; template <class U> int m(U &u) { return static_cast<In &>(u).get<int>(1); } };
int main() { return D<int>().a(); }
struct Functions { int only(); int only(int); };
template <class X> int functions(X &x) { return static_cast<Functions &>(x).only<int>(); }
