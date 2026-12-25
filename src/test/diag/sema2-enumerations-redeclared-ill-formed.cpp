/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.enum]/3: an enumeration redeclared otherwise, where the underlying
   types depend in each instantiation */
enum Fixed : int;
enum Fixed;
template <class T> struct S {
    enum class Of : T;
    enum class Int : int;
    enum Unscoped : T { a, b, c, d };
};
template <class T> enum class S<T>::Of : int {};
template <class T> enum class S<T>::Int : T {};
S<int> same;
S<short> other;
S<bool> narrow;
template <class T> int local()
{
    enum E : int;
    enum E : T;
    enum E : int { e };
    return e;
}
int fine = local<int>(), wrong = local<short>();
struct Plain { enum class E; };
template <class T> enum class Plain::E { e };
template <class T> struct Atomic { enum E : T { e }; };
Atomic<_Atomic(int)> atomic;
