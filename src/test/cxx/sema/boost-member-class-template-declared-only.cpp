// Boost mpl/numeric_cast.hpp: a member class template only declared in a
// class template does not declare the name in the namespace; a later
// namespace-scope template of the name is a new one ([temp.mem]/1).
// EXPECT: pass
namespace n {
struct na {};
template<class A, class B> struct or_ { };
template<> struct or_<na, na> { template<class T1, class T2, class T3 = na> struct apply : or_<T1, T2> {}; };
template<class S, class T> struct nc { template<class N> struct apply; };
template<class F, class T1 = na, class T2 = na> struct apply;
template<class F> struct apply0;
}
