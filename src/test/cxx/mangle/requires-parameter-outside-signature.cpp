/* [abi:mangle.function-param] [impl.clang]: the parameter of a
   requires-expression written in no function's parameters or trailing return
   type (an alias template's, a default template-argument's, a leading return
   type's) is a level further out: fL0p_, not fp_. */
template<bool B>struct C{};struct Z{int zz;};
template<class F>using V=C<requires(F f){f.zz;}>;
template<class F>void a(C<requires(F f){f.zz;}>*){}
template<class F>void b(V<F>*){}
template<class F>C<requires(F f){f.zz;}>* c(F){return 0;}
template<class F>V<F>* d(F){return 0;}
template<class F>auto e(F)->C<requires(F f){f.zz;}>* {return 0;}
template<class F>auto g(F x)->C<requires(F f){f.zz;x.zz;}>* {return 0;}
template<class T,bool B=requires(T t){t.zz;}>struct D{};
template<class T>void h(D<T>*){} template<class T>D<T>*i(T){return 0;}
void u(){a<Z>(0);b<Z>(0);c(Z{});d(Z{});e(Z{});g(Z{});h((D<Z>*)0);i(Z{});}
// MANGLE: _Z1aI1ZEvP1CIXrQT__Xdtfp_2zzEEE
// MANGLE: _Z1bI1ZEvP1CIXrQT__XdtfL0p_2zzEEE
// MANGLE: _Z1cI1ZEP1CIXrQT__XdtfL0p_2zzEEES2_
// MANGLE: _Z1dI1ZEP1CIXrQT__XdtfL0p_2zzEEES2_
// MANGLE: _Z1eI1ZEP1CIXrQT__Xdtfp_2zzEEES2_
// MANGLE: _Z1gI1ZEP1CIXrQT__Xdtfp_2zzXdtfL0p_2zzEEES2_
// MANGLE: _Z1hI1ZEvP1DIT_XrQS2__XdtfL0p_2zzEEE
// MANGLE: _Z1iI1ZEP1DIT_XrQS2__XdtfL0p_2zzEEES2_
