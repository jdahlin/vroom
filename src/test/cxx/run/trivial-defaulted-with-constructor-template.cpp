/* [class.prop]/2: __is_trivial of a class with X() = default beside a constructor template: the defaulted
   constructor is the default constructor (clang's answers; libstdc++'s std::vector<T>, whose
   __is_bitwise_relocatable asks) */
struct A {
    A() = default;
    template <class I> A(I, I) {}
    int *p;
};
struct C {
    C() = default;
    template <class I> C(I, I) {}
    C(const C &) {}
};
struct D {
    D() {}
    template <class I> D(I, I) {}
};
struct G {
    G() = default;
    template <class I> G(I, I) {}
    int *p = nullptr;
};
static_assert(__is_trivial(A));
static_assert(!__is_trivial(C) && !__is_trivially_copyable(C));
static_assert(!__is_trivial(D) && __is_trivially_copyable(D));
static_assert(!__is_trivial(G) && __is_trivially_copyable(G));
int main() { return 0; }
