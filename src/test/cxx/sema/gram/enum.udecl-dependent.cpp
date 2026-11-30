// [enum.udecl]/1: "The elaborated-enum-specifier shall not name a dependent
// type": an error of the template's definition ([temp.res]/8), with no
// specialization of it.
template <class T> struct S {
    using enum T::E; // expected-error {{using-enum cannot name a dependent type}}
};
namespace N {
enum class E { a };
}
template <class T> struct R {
    using enum N::E;
};
R<int> r;
