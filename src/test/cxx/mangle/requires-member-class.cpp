// [abi:mangle.structure]: the requires-clause of a member function of a member class: the class template it depends on is
// further out, and it names aliases of both classes.
template <class T> struct A {
    using Outer = T;
    struct B {
        using Inner = T;
        // MANGLE: _ZN1AIiE1B4sizeEvQltstT_Li100E
        void size() requires(sizeof(T) < 100) {}
        // MANGLE: _ZN1AIiE1B5outerEvQltstT_Li100E
        void outer() requires(sizeof(Outer) < 100) {}
        // MANGLE: _ZN1AIiE1B5innerEvQltstT_Li100E
        void inner() requires(sizeof(Inner) < 100) {}
        // MANGLE: _ZN1AIiE1BC2EvQltstT_Li99E
        B() requires(sizeof(T) < 99) {}
        struct C {
            // MANGLE: _ZN1AIiE1B1C4deepEvQltstT_Li100E
            void deep() requires(sizeof(T) < 100) {}
        };
    };
};
template <class T> struct A<T *> {
    struct B {
        // MANGLE: _ZN1AIPiE1B7partialEvQltstT_Li100E
        void partial() requires(sizeof(T) < 100) {}
    };
};
void use() {
    A<int>::B b;
    b.size();
    b.outer();
    b.inner();
    A<int>::B::C c;
    c.deep();
    A<int *>::B p;
    p.partial();
}
