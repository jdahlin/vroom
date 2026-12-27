//% flags -std=c++20
/* [enum.udecl]/1: the elaborated-enum-specifier shall not name a dependent
   type: an error of the template's definition, in a class template or a
   function template, alone or as a simple-template-id's argument */
/* diag-differs: clang words it "using-enum cannot name a dependent type" */
enum class E { a };
template <class T> using A = T;
template <class T> struct X1 { using enum T; };
template <class T> struct X2 { using enum A<T>; };
template <class T> void f1() { using enum T; }
template <class T> void f2() { using enum A<T>; }
