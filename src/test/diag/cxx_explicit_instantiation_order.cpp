/* diag-vpp-flags: -std=c++14 */
/* [temp.spec]/5: an explicit instantiation after the explicit
   specialization's declaration has no effect; a function template defined
   after its explicit instantiation is defined by the end of the unit, one
   never defined is an error there; [temp.expl.spec]/2: a variable template
   is specialized in a namespace that encloses it */
/* diag-differs: clang warns that the instantiations after a specialization
   have no effect, and points at the template's name */
template <typename T> void f0(T);
template <> void f0(long);
template void f0(long);
template <typename T> struct X0 { struct Inner; };
template <> struct X0<long>::Inner;
template struct X0<long>::Inner;
template <typename T> void f1(T);
template void f1(int);
template <typename T> void f1(T) {}
template <typename T> void f2(T);
template void f2(int);
namespace n1 { template <typename T> T pi = T(3); }
namespace use { using namespace n1; template <> double pi<double> = 5.2; }
