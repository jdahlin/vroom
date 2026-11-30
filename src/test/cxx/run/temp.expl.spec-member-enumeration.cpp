// [temp.expl.spec]/1.7: a member enumeration of a class template explicitly
// specialized for an implicit instantiation: its enumerators, not the
// template's definition's
template<class T> struct A {
  enum E : T;
  enum class S : T;
};
template<> enum A<int>::E : int { eint = 3 };
template<> enum class A<int>::S : int { sint = 5 };
template<class T> enum A<T>::E : T { eT = 7 };
template<class T> enum class A<T>::S : T { sT = 11 };
template<> enum class A<char>::S : char { schar = 13 };

static_assert(A<int>::eint == 3);
static_assert(static_cast<int>(A<int>::S::sint) == 5);
static_assert(A<long>::eT == 7);
static_assert(static_cast<int>(A<char>::S::schar) == 13);

// [temp.inst]/3: a scoped member enumeration's definition is instantiated
// where it is named, also by a using-enum-declaration
template<class T> struct B { enum class U : T; };
template<class T> enum class B<T>::U : T { u1 = 17, u2 };
using enum B<long>::U;
int scoped() { return static_cast<int>(u2) + static_cast<int>(B<int>::U::u1); }

int main() {
  if (scoped() != 35)
    return 1;
  return A<int>::eint + static_cast<int>(A<int>::S::sint) + A<char>::eT +
         static_cast<int>(A<char>::S::schar) + static_cast<int>(A<long>::S::sT);
}
