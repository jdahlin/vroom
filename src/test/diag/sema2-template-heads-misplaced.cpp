/* diag-vxx-flags: -ferror-limit=0 -std=c++20 -fsema2 */
/* [temp.mem], [temp.expl.spec]: too many, too few and misplaced template-heads,
   each reported once, and none taken for the next declaration */
template <class T> struct X { template <class U> void f(U); void g(); static int s; struct N; };
template <class T> template <class U> void X<T>::g() {}
template <class T> void X<T>::f(int) {}
template <> template <> void X<int>::g() {}
template <> void X<char>::f(int) {}
template <> template <> template <> void X<long>::f(int) {}
template <class T> template <class U> int X<T>::s = 1;
void X<short>::g() {}
int X<short>::s = 2;
template <> struct X<int> *fp<int>();
template <class T> struct X<T> tf(auto x, X<auto> y);
template struct X<int> {};
template struct X<double>::N;
struct X<float>;
template <class T> void p<T>(T);
template <class T> void q(T); template <class T> void q<T *>(T *);
template <class T> struct Y { template <class U> template <class W> void h(); template <class U> template <class W> friend void X<U>::f(W); };
auto l = [] {}; template <> void decltype(l)::operator()<int>() const; template void decltype(l)::operator()() const; template <class T> int decltype(l)::x<T *>;
template <> template <class T> void X<unsigned>::f(auto) {}
template <class T> void r(void (*)(auto), auto) {}
template <class T> int *pv<T *>; template <> int pw<int>;
struct Q { template <> void z<int>(); template <class T> static int w = sizeof(T); template <class T> int bad; template <class T> static auto a; template <class T> static int in = 3; };
