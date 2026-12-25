/* diag-vxx-flags: -std=c++20 -fsema2 -target aarch64-linux-gnu */
/* what a class template's name, a template's parameter and a class named in
   one stand for where they are written */
template <typename T> struct A { };
/* [class.pre]/2: no injected-class-name in the base-clause */
template <typename T> struct B : A<B> { };
template <typename T> struct Named : A<Named<T>> { };

/* [temp.local]/9: a member of a non-dependent base hides the parameter */
struct Base { int U; };
template <typename T> struct Derived : Base { template <typename U> void f(); };
template <typename T> template <typename U> void Derived<T>::f() { U u; }

/* [basic.lookup.unqual]/10: a friend's template-arguments are names of the
   class granting friendship */
struct Granting {
    typedef int N;
    template <typename T> void k();
};
struct Granted {
    typedef char N;
    friend void Granting::k<N>();
    friend explicit A<int>::A();
};

/* [basic.scope.pdecl]/7: H is a member of the namespace */
template <template <class H *> class> struct Takes { H *x; };
H *in_namespace;
template <Unknown *P, int I> struct Unknowing { Missing *x; int y; };

/* [impl.clang]: a default argument in error, of a template all the same */
constexpr Absent absent = 0;
template <typename T, int I = absent> struct Defaulted { Defaulted(T); };
Defaulted deduced{5};
Defaulted<int, 1> given{5};

/* [temp.local]/6: no declaration of a parameter's name in its scope */
template <typename U> struct Members {
    int *U;
    struct Nested { static int U; int U : 3; };
    void f(int U);
};
template <typename U> struct Types { using U = int; enum { U }; };
template <typename U> struct Enumerations { enum U { e }; };
template <typename U> struct Templates { template <typename V> struct U; };
template <typename U> void block(void (*)(int U))
{
    int U;
    { int U; }
    auto lambda = [](int U) { };
}
template <typename U> void bound() { int two[2] = {1, 2}; auto [U, x] = two; }
template <template <class> class U> void of_template() { typedef int U; }
struct Outside { template <typename U> void f(); };
template <typename U> void Outside::f() { struct Local { int U; }; }
template <typename U> concept Requires = requires(int U) { 1; };
