/* diag-vpp-flags: -std=c++98 */
/* [temp.expl.spec]/2: a member of a class template's specialization is
   explicitly specialized in a namespace that encloses the class; [temp.expl.spec]/5:
   a member template of an explicitly specialized class is defined without
   template<>; C++03 [conv.ptr]/1: any integral constant expression of value
   zero is a null pointer constant */
/* diag-differs: clang points at the declarator-id, and warns about the
   null pointer constant (-Wnon-literal-null-conversion) */
namespace N0 {
template <typename T> struct X0 { static T member; struct Inner; void f(T); };
}
namespace N1 {
template <> double N0::X0<double>::member = 3.14;
template <> struct N0::X0<unsigned>::Inner {};
}
template <> struct N0::X0<float>::Inner {};
template <typename T> struct A;
template <> struct A<char> { template <typename U> void g(char, U); };
template <> template <typename U> void A<char>::g(char, U) {}
void *p = int();
