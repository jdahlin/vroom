//% flags -x c++ -std=c++20
/* diag-differs: clang names the missing space */
/* [temp.names]/3 (a statement: vm<L<int>>=8 was a shift): only a >> is split to end a template-argument-list: a >= or
   >>= behind one is the whole operator */
template <class T> struct L {};
template <class T> int vm = 5;
void f()
{
    vm<int>=7;
}
void g()
{
    vm<L<int>>=8;
}
