/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.conv.fct], [over.over], [conv.ptr]/3: what is ill-formed of
   conversion functions and of the names of them */

/* a class defined in the conversion-type-id is declared, and no conversion
   function */
struct A {
    operator struct S { int n; } ();
} a;
A::S s = a;

/* of an ambiguous base class */
struct Base { operator int(); int n; };
struct Left : Base {};
struct Right : Base {};
struct Both : Left, Right { using Left::operator int; };
int converted(Both b) { return b; }
struct Named : Both { int f() { return sizeof(Base::n) + Base::n; } };
Base &cast(Both &b) { return static_cast<Base &>(b); }

/* the address of one beside a template: the target chooses */
struct T {
    operator int();
    template <class U> operator U();
};
int (T::*target)() = &T::operator int;
auto only = &T::operator char;
auto either = &T::operator int;
char (T::*other)() = &T::operator int;
template <class U> auto address() { return &T::operator U; }
auto one = address<char>();
auto two = address<int>();

/* of a dependent type, reported where its type is written */
template <class U> struct R {
    operator U
    *
    ();
};
R<int &> r;
