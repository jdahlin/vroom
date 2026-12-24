/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [basic.types]/8, [temp.spec]/8: no variable or data member is instantiated with type void or a function type; [dcl.enum]/2: nor an enumeration's underlying type with an array's */
template <class T> extern T v;
using V = decltype(v<void>);
template <class T> extern T w;
using W = decltype(w<int()>);
template <class T> struct S { static T s; T d; };
S<int()> s;
template <class T> struct K { enum E : T { y }; };
int z = sizeof(K<int[2]>);

/* ... which is a failure of substitution where one is asked for */
template <class T> T u;
template <class T> concept C = requires { u<T>; };
static_assert(!C<void> && !C<const void> && !C<int()> && C<int> && C<int &>);
