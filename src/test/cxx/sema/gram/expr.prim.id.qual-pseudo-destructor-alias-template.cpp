// [expr.prim.id.qual]/1, [basic.lookup.qual]/6: the type-name before ::~ of a
// pseudo-destructor may be an alias template's specialization naming a scalar.
template <typename T> using id = T;
struct A {
    template <typename T> using id = T;
};
void test(int *p) {
    p->~id<int>();
    p->id<int>::~id<int>();
    p->A::template id<int>::~id<int>();
}

using I = int;
void global_scope(int *p) {
    using I = double;
    p->::id<int>::~I();
}
struct B {
    template <typename T> using id = T;
};
void not_last(int *p) {
    p->B::id<int>::id<int>::~id<int>(); // expected-error {{shall name}}
}
using type = int;
template <typename T> using bad = typename id<T>::type; /*% error */
void leak(int *p) {
    p->bad<int>::~bad<int>(); // expected-error {{}}
}
