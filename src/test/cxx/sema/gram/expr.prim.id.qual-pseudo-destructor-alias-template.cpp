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
