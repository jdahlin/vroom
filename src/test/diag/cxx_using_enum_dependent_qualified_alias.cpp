//% flags -std=c++20
/* [enum.udecl]/1, [temp.alias]/2, [basic.lookup.qual]/1: a qualified alias
   template's specialization of a dependent argument is the argument, however
   many namespaces qualify it; one that is a type of no parameter is not
   dependent */
/* diag-differs: clang words them "using-enum cannot name a dependent type" */
enum class E { v };
namespace M {
namespace N {
template <class U> using A = U;
template <class U> using Always = E;
} // namespace N
} // namespace M
namespace K {
template <class U> using A = U;
}
template <class T> struct Deep {
    using enum M::N::A<T>;
};
template <class T> struct Shallow {
    using enum K::A<T>;
};
template <class T> struct Fine {
    using enum M::N::Always<T>;
};
/* the arguments of a base template-id name no base: B is not a base of D and
   does not hide T */
template <class> struct X {};
namespace P {
struct B {
    enum T { a };
};
} // namespace P
template <class T> struct D : X<P::B> {
    using enum T;
};
