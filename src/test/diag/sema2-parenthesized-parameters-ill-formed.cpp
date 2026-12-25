/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.deduct.type]/8: `(N)` is no `N`: not deduced */
template <int N> struct S {};
template <int N> int s(S<(N)>);
template <int N> int a(int (&)[(N)]);
template <class T> struct P;
template <int N> struct P<S<(N)>> {};
S<3> three;
int array[4];
int e1 = s(three), e2 = a(array);
int fine = s<3>(three) + a<4>(array);
template <class T> struct D {
    typename T::error e;
};
void f(D<double> *p)
{
    delete p;
}
