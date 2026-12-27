/* [abi:closure-types] [impl.clang]: a closure type in an init-capture, or in a
   default argument of a lambda-expression's parameter, is of the function
   around it and numbered before that lambda's. */
inline int k(){auto l=[](int x=[](int y){static int n;return ++n+y;}(1)){static int o;return x+ ++o;};auto m=[](int z){static int p;return ++p;};return l()+m(1);}
int u1(){return k();}
inline int k2(){auto l=[c=[](int y){static int n;return ++n+y;}(1)](int x){static int o;return x+ ++o+c;};return l(1);}
int u2(){return k2();}
inline int k3(){auto l=[](int x)->decltype([](int y){static int n;return ++n+y;}(1)){static int o;return x+ ++o;};return l(1);}
int u3(){return k3();}
template<class T>int t(){auto l=[](int x=[](int y){static int n;return ++n+y;}(1)){static int o;return x+ ++o;};auto m=[](int z){static int p;return ++p;};return l()+m(1);}
int v1(){return t<int>();}
template<class T>int t2(){auto l=[c=[](int y){static int n;return ++n+y;}(1)](int x){static int o;return x+ ++o+c;};return l(1);}
int v2(){return t2<int>();}
template<class T>int t3(){auto l=[](int x){static int o;return [](int x){static int q;return x+ ++q;}(x);};return l(1)+[](int x=[](int y){static int n;return ++n+y;}(1),int z=[](int y){static int n2;return ++n2+y;}(1)){static int o;return x+ ++o;}();}
int v3(){return t3<int>();}
inline int j4(){auto l=[](int x){static int o;return [](int x){static int q;return x+ ++q;}(x);};return l(1)+[](int x=[](int y){static int n;return ++n+y;}(1),int z=[](int y){static int n2;return ++n2+y;}(1)){static int o;return x+ ++o;}();}
int v4(){return j4();}
inline int k5(){auto l=[c=1,d=[c=2](int y){return y+c;}(1)](int x)->decltype(c+x){return x+c+d;};return l(1);}
int v5(){return k5();}
// MANGLE: _Z1kv
// MANGLE: _Z1tIiEiv
// MANGLE: _Z2j4v
// MANGLE: _Z2k2v
// MANGLE: _Z2k3v
// MANGLE: _Z2k5v
// MANGLE: _Z2t2IiEiv
// MANGLE: _Z2t3IiEiv
// MANGLE: _Z2u1v
// MANGLE: _Z2u2v
// MANGLE: _Z2u3v
// MANGLE: _Z2v1v
// MANGLE: _Z2v2v
// MANGLE: _Z2v3v
// MANGLE: _Z2v4v
// MANGLE: _Z2v5v
// MANGLE: _ZZ1kvENKUliE0_clEi
// MANGLE: _ZZ1kvENKUliE1_clEi
// MANGLE: _ZZ1kvENKUliE_clEi
// MANGLE: _ZZ1tIiEivENKUliE0_clEi
// MANGLE: _ZZ1tIiEivENKUliE_clEi
// MANGLE: _ZZ2j4vENKUliE0_clEi
// MANGLE: _ZZ2j4vENKUliE1_clEi
// MANGLE: _ZZ2j4vENKUliE_clEi
// MANGLE: _ZZ2j4vENKUliiE_clEii
// MANGLE: _ZZ2k2vENKUliE0_clEi
// MANGLE: _ZZ2k2vENKUliE_clEi
// MANGLE: _ZZ2k3vENKUliE_clEi
// MANGLE: _ZZ2k5vENKUliE0_clEi
// MANGLE: _ZZ2k5vENKUliE_clEi
// MANGLE: _ZZ2t2IiEivENKUliE0_clEi
// MANGLE: _ZZ2t2IiEivENKUliE_clEi
// MANGLE: _ZZ2t3IiEivENKUliE_clEi
// MANGLE: _ZZ2t3IiEivENKUliiE_clEii
// MANGLE: _ZZZ1kvENKUliE0_clEiE1o
// MANGLE: _ZZZ1kvENKUliE1_clEiE1p
// MANGLE: _ZZZ1kvENKUliE_clEiE1n
// MANGLE: _ZZZ1tIiEivENKUliE0_clEiE1p
// MANGLE: _ZZZ1tIiEivENKUliE_clEiE1o
// MANGLE: _ZZZ1tIiEivENKUliE_clEiEd_NKUliE_clEi
// MANGLE: _ZZZ2j4vENKUliE0_clEiE1n
// MANGLE: _ZZZ2j4vENKUliE1_clEiE2n2
// MANGLE: _ZZZ2j4vENKUliE_clEiE1o
// MANGLE: _ZZZ2j4vENKUliE_clEiENKUliE_clEi
// MANGLE: _ZZZ2j4vENKUliiE_clEiiE1o
// MANGLE: _ZZZ2k2vENKUliE0_clEiE1o
// MANGLE: _ZZZ2k2vENKUliE_clEiE1n
// MANGLE: _ZZZ2k3vENKUliE_clEiE1o
// MANGLE: _ZZZ2t2IiEivENKUliE0_clEiE1o
// MANGLE: _ZZZ2t2IiEivENKUliE_clEiE1n
// MANGLE: _ZZZ2t3IiEivENKUliE_clEiE1o
// MANGLE: _ZZZ2t3IiEivENKUliE_clEiENKUliE_clEi
// MANGLE: _ZZZ2t3IiEivENKUliiE_clEiiE1o
// MANGLE: _ZZZ2t3IiEivENKUliiE_clEiiEd0_NKUliE_clEi
// MANGLE: _ZZZ2t3IiEivENKUliiE_clEiiEd_NKUliE_clEi
// MANGLE: _ZZZZ1tIiEivENKUliE_clEiEd_NKUliE_clEiE1n
// MANGLE: _ZZZZ2j4vENKUliE_clEiENKUliE_clEiE1q
// MANGLE: _ZZZZ2t3IiEivENKUliE_clEiENKUliE_clEiE1q
// MANGLE: _ZZZZ2t3IiEivENKUliiE_clEiiEd0_NKUliE_clEiE1n
// MANGLE: _ZZZZ2t3IiEivENKUliiE_clEiiEd_NKUliE_clEiE2n2
