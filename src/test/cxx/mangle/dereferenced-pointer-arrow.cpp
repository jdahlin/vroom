/* [abi:expressions] [impl.clang]: the object of an arrow is encoded as it is
   written, with its own dereference; decltype(&f<T>) is no entity's. */
template<class T>void s(T);
template<class T>decltype(&s<T>) f(T){return 0;}
struct G{int k(int);template<class T>int m(T);};
template<class T>auto g1(T u,G**p)->decltype((*p)->k(u)){return 0;}
template<class T>auto g3(T u,G*p)->decltype(p->k(u)){return 0;}
template<class T>auto g4(T u,G*p)->decltype((*p).k(u)){return 0;}
template<class T>auto g5(T u,G**p)->decltype((**p).k(u)){return 0;}
template<class T>auto g6(T u,G**p)->decltype((*p)->m(u)){return 0;}
template<class T>auto g7(T u,G*p)->decltype((p+1)->k(u)){return 0;}
void z(G**p){f(1);g1(1,p);g3(1,*p);g4(1,*p);g5(1,p);g6(1,p);g7(1,*p);}
// MANGLE: _Z1fIiEDTad1sIT_EES0_
// MANGLE: _Z1zPP1G
// MANGLE: _Z2g1IiEDTclptdefp0_1kfp_EET_PP1G
// MANGLE: _Z2g3IiEDTclptfp0_1kfp_EET_P1G
// MANGLE: _Z2g4IiEDTcldtdefp0_1kfp_EET_P1G
// MANGLE: _Z2g5IiEDTcldtdedefp0_1kfp_EET_PP1G
// MANGLE: _Z2g6IiEDTclptdefp0_1mfp_EET_PP1G
// MANGLE: _Z2g7IiEDTclptplfp0_Li1E1kfp_EET_P1G
