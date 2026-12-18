/* diag-flags: -x c++ -std=c++11 */
/* diag-differs: vcc's wording; clang says use of undeclared identifier */
// A name only a dependent base could supply is not found at an
// instantiation either: the error is the template definition's, so the
// instantiation Foo<Base> adds none.
template <class T> struct Bar {};
template <typename T> struct Foo : T {
    Bar<TypeInBase> x;
};
struct Base {
    typedef int TypeInBase;
};
Foo<Base> y;
