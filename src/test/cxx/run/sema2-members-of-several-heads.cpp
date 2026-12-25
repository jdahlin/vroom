/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem], [temp.expl.spec]/16: members defined outside their classes with
   several template-heads, specializations of members, and abbreviated member
   templates: each declaration has its own template-heads */
extern "C" int printf(const char *, ...);
template <class T> concept Small = sizeof(T) <= 4;
template <class T> struct A {
    template <class U> struct B { template <class V> static int g(V); int h(auto x, Small auto y); static const int n; enum E : int; enum class F : int; };
    template <class U> static int f(U);
    static int k(auto x);
    template <class U> static int v;
    int plain(int);
    struct In { int z(); };
};
template <class T> template <class U> template <class V> int A<T>::B<U>::g(V) { return sizeof(T) * 100 + sizeof(U) * 10 + sizeof(V); }
template <class T> template <class U> int A<T>::B<U>::h(auto x, Small auto y) { return sizeof(x) * 10 + sizeof(y) + sizeof(T) + sizeof(U); }
template <class T> template <class U> const int A<T>::B<U>::n = sizeof(T) + sizeof(U);
template <class T> template <class U> enum A<T>::B<U>::E : int { e = sizeof(U) };
template <class T> template <class U> enum class A<T>::B<U>::F : int { f = sizeof(T) };
template <class T> template <class U> int A<T>::f(U) { return 1; }
template <class T> int A<T>::k(auto x) { return sizeof(x); }
template <class T> template <class U> int A<T>::v = sizeof(U) + 1;
template <class T> int A<T>::plain(int a) { return a + sizeof(T); }
template <class T> int A<T>::In::z() { struct L { int q(char) { return 1 + sizeof(T); } }; return L().q(1); }
template <> template <class U> int A<char>::f(U) { return 2; }
template <> template <> int A<char>::f(short) { return 3; }
template <> int A<short>::k(auto x) { return 40 + sizeof(x); }
template <> template <> int A<char>::v<long> = 77;
template <> template <class U> struct A<short>::B { int own() { return 5; } };
template <> template <> struct A<short>::B<char> { int own() { return 6; } };
template <> int A<long>::plain(int a) { return -a; }
template <class T, class U> int both(T, U, auto z) requires Small<T> { return sizeof(T) + sizeof(U) + sizeof(z); }
template <class T> int pick(T) { return 1; } template <> int pick<int>(int) { return 2; } template <> int pick(char) { return 3; }
struct S { template <class T> struct M; template <> struct M<int> { int a() { return 8; } }; template <class T> static int t; int p = 3;
    template <class T> friend int look(S s, T) { return s.p; } friend int look2(S s, auto x) { return s.p + sizeof(x); } };
template <class T> int S::t = sizeof(T);
template struct A<int>; template int A<int>::f(long); template int both(char, int, long);
int main() {
    printf("%d %d\n", A<char>::B<short>::e, (int)A<int>::B<short>::F::f);
    printf("%d %d %d\n", A<char>::B<short>::g(1), A<char>::B<short>().h(1L, 'c'), A<char>::B<short>::n);
    printf("%d %d %d %d %d\n", A<int>::f(1), A<char>::f(1), A<char>::f((short)1), A<int>::k(1L), A<short>::k('a'));
    printf("%d %d %d %d\n", A<int>::v<char>, A<char>::v<long>, A<short>::B<int>().own(), A<short>::B<char>().own());
    printf("%d %d %d %d\n", A<long>().plain(4), A<int>().plain(4), A<int>::In().z(), both('a', 1, 2L));
    printf("%d %d %d %d %d %d %d\n", pick(1), pick('a'), pick(1L), S::M<int>().a(), S::t<short>, look(S(), 1), look2(S(), 1L));
}
