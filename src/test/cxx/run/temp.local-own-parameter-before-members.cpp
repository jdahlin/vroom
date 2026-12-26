/* [temp.local]/8, /9: a member of a class and of its base hides the class
   template's parameter in a member's definition outside the class, not the
   member template's own */
int wrong = 0;
struct Base { int U = 1; };
template <typename T> struct A { int U = 2; int T1 = 3; template <typename U> U f(); template <typename V> struct N; };
template <typename T> template <typename U> U A<T>::f() { U u = 4; return u; }
template <typename T> template <typename U> struct A<T>::N { int V = 5; template <typename V> V g(); int h(); };
template <typename T> template <typename U> template <typename V> V A<T>::N<U>::g() { V v = 6; U u = 7; return v + u; }
template <typename T> template <typename V> int A<T>::N<V>::h() { return V; }
struct D : Base { template <typename U> U f(); };
template <typename U> U D::f() { U u = 8; struct Local { int V = 9; int g() { return V; } }; return u + Local().g(); }
template <typename U> struct E : Base { int f(); };
template <typename U> int E<U>::f() { return U; }
int main()
{
    if (A<int>().f<short>() != 4) wrong = 1;
    if (A<int>::N<int>().g<long>() != 13) wrong = 2;
    if (A<int>::N<int>().h() != 5) wrong = 3;
    if (D().f<int>() != 17) wrong = 4;
    if (E<char>().f() != 1) wrong = 5;
    return wrong;
}
