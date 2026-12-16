// review cases: brace elision with a designator, noexcept member pointer ranking, a member function
// taking a const reference beside char *, a default before an empty pack, nested disjunctions
struct B { int a[2]; int b; };
char h(B);
long h(...);
static_assert(sizeof(decltype(h({1, 2, .b = 3}))) == 1);
struct C { void g() noexcept; };
int k(void (C::*)() noexcept);
char k(void (C::*)());
static_assert(sizeof(decltype(k(&C::g))) == sizeof(int));
struct D {
    D(const char *) {}
    void m(const D &) {}
    char m(char *) { return 1; }
};
void n(D d) {
    static_assert(__is_same(decltype(d.m("x")), void));
    d.m("x");
}
struct E { using ok = int; };
template<class T, class U = T, typename U::ok...> char p(T *);
long p(...);
static_assert(sizeof(decltype(p((E *)0))) == 1);
template <class T> concept C0 = true;
template <class T> concept C1 = C0<T> || C0<T>;
template <class T> concept C2 = C1<T> || C1<T>;
template <class T> concept C3 = C2<T> || C2<T>;
template <class T> concept C4 = C3<T> || C3<T>;
template <class T> concept C5 = C4<T> || C4<T>;
template <class T> concept C6 = C5<T> || C5<T>;
template <class T> concept C7 = C6<T> || C6<T>;
template <class T> concept C8 = C7<T> || C7<T>;
template <class T> concept C9 = C8<T> || C8<T>;
template <class T> concept C10 = C9<T> || C9<T>;
template <class T> concept C11 = C10<T> || C10<T>;
template <class T> concept C12 = C11<T> || C11<T>;
template <class T> concept C13 = C12<T> || C12<T>;
template <class T> concept C14 = C13<T> || C13<T>;
template <class T> concept C15 = C14<T> || C14<T>;
template <class T> concept C16 = C15<T> || C15<T>;
template <class T> concept C17 = C16<T> || C16<T>;
template <class T> concept C18 = C17<T> || C17<T>;
template <class T> concept C19 = C18<T> || C18<T>;
template <class T> concept C20 = C19<T> || C19<T>;
template <class T> concept C21 = C20<T> || C20<T>;
template <class T> concept C22 = C21<T> || C21<T>;
template <class T> concept C23 = C22<T> || C22<T>;
template <class T> concept C24 = C23<T> || C23<T>;
template <class T> concept C25 = C24<T> || C24<T>;
template <class T> concept C26 = C25<T> || C25<T>;
template <class T> concept C27 = C26<T> || C26<T>;
template <class T> concept C28 = C27<T> || C27<T>;
template <class T> concept C29 = C28<T> || C28<T>;
template <class T> concept C30 = C29<T> || C29<T>;
template <C30 T> int q(T) { return 0; }
/* designators out of order leave a candidate viable */
struct R { int x, y; };
char rr(R);
long rr(int, int);
static_assert(sizeof(decltype(rr({.y = 1, .x = 2}))) == 1);
/* a const array alias keeps its dependent bound */
template <int N> using Arr = int[N];
template <int N> char ar(const Arr<N> &);
extern const int three[3];
static_assert(sizeof(decltype(ar(three))) == 1);
/* a braced cast of the member's class is that whole member */
struct V { int n; };
struct W { V b; V extra; };
struct X { V first; V b; };
char wx(W);
long wx(X);
static_assert(sizeof(decltype(wx({V{1}, .b = {2}}))) == sizeof(long));
/* an expression that only begins with the member class's name */
struct Y { int a, z; };
struct Z { Y b; int extra; };
char yz(Z);
char yz(int, int);
void over() {
    int Y = 1;
    static_assert(sizeof(decltype(yz({Y + 0, 3, .extra = 2}))) == 1);
}
int main() { return q(0); }
