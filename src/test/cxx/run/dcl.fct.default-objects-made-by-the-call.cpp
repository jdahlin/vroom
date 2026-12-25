/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.fct.default]/9: "A default argument is evaluated each time the function is called with no argument for
// the corresponding parameter": its objects' destructors are needed by such a call alone; without one the
// class pointed to may stay incomplete (JSC's RefPtr<RegisterID>)
extern "C" int printf(const char *, ...);
struct Traits { template <class T> static void drop(T *p) { if (p) p->deref(); } };
template <class T> struct Ptr {
    T *p; Ptr(decltype(nullptr)) : p(nullptr) {} Ptr(T *q) : p(q) {} Ptr(const Ptr &) = delete;
    ~Ptr() { Traits::drop(p); }
};
struct Never;
struct Uses { void f(Ptr<Never> = nullptr); void g(const Ptr<Never> & = nullptr); int h(int = (Ptr<Never>(nullptr), 1)); };
struct Known { int n; void deref() { printf("deref %d\n", n); } };
Known one{1}, two{2};
int by_value(Ptr<Known> p = &one) { return p.p->n; }
int within(int i = (Ptr<Known>(&two), 3)) { return i; }
int nested(int i = within()) { return i + 1; }
// ([expr.call]/6: whether a parameter is destroyed when the function returns or behind the full-expression is
// implementation-defined: nothing is printed between)
int main() { int n = by_value(); printf("%d\n", n); n = nested(); printf("%d\n", n); printf("%d\n", nested(8)); }
