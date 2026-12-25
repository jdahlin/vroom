// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [over.match.viable]/3: a friend whose constraint is not satisfied is not
// viable, so it does not stop the template's deduction
template <class T> struct A {
    friend int f(A &) requires(sizeof(T) == 1) { return 0; }
};
template <class T> char f(T &);
void g() {
    A<int> a;
    static_assert(sizeof(f(a)) == 1);
}

// [over.over]: a non-deduced return type inside a pointer is compared once
// substituted
template <class T> struct Box { using type = long; };
template <class T> typename Box<T>::type *h(T);
char pick(int *(*)(int));
long pick(long *(*)(int));
static_assert(sizeof(pick(h)) == sizeof(long));

// [temp.arg.explicit]/4: an empty pack typed by a defaulted parameter
struct Good { using type = int; };
template <class T = Good, typename T::type...> int defaulted() { return 1; }
int x = defaulted<>();
int y = defaulted<Good>();

// [expr.prim.this]/2: this in the trailing requires-clause of a generic
// lambda and of a const member template
struct S {
    void f() {
        auto l = [](auto v) requires __is_same(decltype(this), S *) {
            return v;
        };
        l(1);
    }
    template <class T>
    int m(T) const requires __is_same(decltype(this), const S *) { return 0; }
};
int use(const S &s) { return sizeof(s.m(1)); }
