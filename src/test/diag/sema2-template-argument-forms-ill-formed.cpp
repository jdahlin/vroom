/* diag-vxx-flags: -std=c++20 -fsema2 */
template <int N> constexpr int v = N;
template <class T> constexpr int fn() { return 9; }
template <class T> concept Small = sizeof(T) == 1;
template <class T> int only(int);
template <class T> struct S {};
/* [temp.arg.type]/1: "A template-argument for a template-parameter which is a
   type shall be a type-id." */
int a = only<v<3>>(0);
int b = only<Small<int>>(0);
S<v<3>> c;
S<Small<int>> d;
S<fn<int>> e;
