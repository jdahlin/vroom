//% flags -x c++ -std=c++20
/* diag-differs: clang names the missing space */
/* [temp.names]/3: only a >> is split to end a template-argument-list: a >= or
   >>= behind one is the whole operator */
template <class T> struct L {};
template <class T> int vm = 5;
int h()
{
    return vm<int>>=5;
}
template <class = L<int>>=3> struct Q;
