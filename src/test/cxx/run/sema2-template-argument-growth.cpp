/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: a substitution reads its specialization's arguments by position:
   the 24 specializations of h made while g<1>'s body is instantiated
   grow the argument table under it (review on #1514).  Exit 45, as clang */
template<int N> int h(){return N;}
template<int N> int g(){return h<N+0>()
    +h<N+1>()
    +h<N+2>()
    +h<N+3>()
    +h<N+4>()
    +h<N+5>()
    +h<N+6>()
    +h<N+7>()
    +h<N+8>()
    +h<N+9>()
    +h<N+10>()
    +h<N+11>()
    +h<N+12>()
    +h<N+13>()
    +h<N+14>()
    +h<N+15>()
    +h<N+16>()
    +h<N+17>()
    +h<N+18>()
    +h<N+19>()
    +h<N+20>()
    +h<N+21>()
    +h<N+22>()
    +h<N+23>()+N;}
int main(){return g<1>();}
