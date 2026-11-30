template<class T> struct A {
  template<class T2> struct B { static const int v = 1; };
  template<class T2> struct B<T2*> { static const int v = 2; };
};
template<> template<class T2> struct A<short>::B { static const int v = 3; };
static_assert(A<char>::B<int*>::v == 2);
static_assert(A<short>::B<int*>::v == 3);
static_assert(A<char>::B<int>::v == 1);
static_assert(A<short>::B<int>::v == 3);
int main() { return A<short>::B<int*>::v + A<char>::B<int*>::v; }
