/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.arg]/2: X::Y as a type argument where only the base class, a template's argument, says that Y is a type */
template <class A> struct Scope {
    A *of;
};
template <class A> struct Reducer {
    using CatchScope = Scope<A>;
    enum Kind { a, b };
};
template <template <class> class... R> struct Assembler;
template <template <class> class R> struct Assembler<R> : R<Assembler<R>> {
    int v = 4;
};
template <class T> struct Optional {
    T value;
};
template <class A> struct Interface {
    using AssemblerT = A;
};
struct Builder : Interface<Assembler<Reducer>> {
    AssemblerT assembler;
    int f()
    {
        Optional<AssemblerT::CatchScope> scope{{&assembler}};
        return scope.value.of->v;
    }
};
template <class T> struct Derived : T {};
struct Constant {
    static const int value = 3;
};
template <int I> struct Sized {
    char c[I];
};
int main()
{
    Optional<Assembler<Reducer>::Kind> k{Assembler<Reducer>::b};
    return !(Builder().f() == 4 && k.value == 1 && sizeof(Sized<Derived<Constant>::value>) == 3);
}
