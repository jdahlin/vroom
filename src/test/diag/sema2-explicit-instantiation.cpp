/* [temp.explicit], [temp.expl.spec]/21: explicit instantiations and
   specializations that are ill-formed */
/* diag-vxx-flags: -std=c++20 -fsema2 */
template <class T> struct Twice {};
template struct Twice<int>;
template struct Twice<int>;
template struct Twice<char>;
extern template struct Twice<char>;
template <class T> struct Undefined;
template struct Undefined<int>;
template <class T> void undefined(T);
template void undefined(int);
namespace N
{
template <class T> struct S {};
template <class T> int v = 0;
}
namespace M
{
template struct N::S<int>;
}
using N::S;
template struct S<char>;
template <class T> void inlined(T)
{
}
template inline void inlined(int);
namespace
{
template <class T> void internal(T)
{
}
}
extern template void internal(int);
template int N::v<int>;
template int N::v<int>;
template <class T> void defaulted(T, int);
template <> void defaulted(int, int = 0);
