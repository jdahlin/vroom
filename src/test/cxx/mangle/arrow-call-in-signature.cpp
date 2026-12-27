/* [abi:expressions]: a call through -> in a signature is pt of the object as
   written, a class with an operator-> too; through an implicit this, dtdefpT. */
struct G{int k(int);int q(long);template<class U>auto a(U u)->decltype(this->k(u)){return 0;} template<class U>auto a2(U u)->decltype((*this).k(u)){return 0;} template<class U>auto b(U u)->decltype(k(u)){return 0;}};
G*gp; G gg; struct P{G*operator->();}pp; struct PP{P operator->();}ppp;
template<class U>auto f(U u,G*g)->decltype(g->k(u)){return 0;} template<class U>auto f2(U u)->decltype(gp->k(u)){return 0;}
template<class U>auto f3(U u)->decltype(pp->k(u)){return 0;} template<class U>auto f4(U u)->decltype(ppp->k(u)){return 0;}template<class U>auto f5(U u)->decltype(gg.k(u)){return 0;}template<class U>auto f6(U u,G*g)->decltype((*g).k(u)){return 0;}
template<class U>auto f7(U u,G(&g)[2])->decltype(g->k(u)){return 0;}
void u(){G ar[2];gg.a(1);gg.a2(1);gg.b(1);f(1,gp);f2(1);f3(1);f4(1);f5(1);f6(1,gp);f7(1,ar);}
// MANGLE: _Z1fIiEDTclptfp0_1kfp_EET_P1G
// MANGLE: _Z2f2IiEDTclptL_Z2gpE1kfp_EET_
// MANGLE: _Z2f3IiEDTclptL_Z2ppE1kfp_EET_
// MANGLE: _Z2f4IiEDTclptL_Z3pppE1kfp_EET_
// MANGLE: _Z2f5IiEDTcldtL_Z2ggE1kfp_EET_
// MANGLE: _Z2f6IiEDTcldtdefp0_1kfp_EET_P1G
// MANGLE: _Z2f7IiEDTclptfp0_1kfp_EET_RA2_1G
// MANGLE: _ZN1G1aIiEEDTclptfpT1kfp_EET_
// MANGLE: _ZN1G1bIiEEDTcldtdefpT1kfp_EET_
// MANGLE: _ZN1G2a2IiEEDTcldtdefpT1kfp_EET_
