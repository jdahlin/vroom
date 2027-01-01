/* The arguments of the loads and stores of a mask's lanes */
typedef int V __attribute__((vector_size(16)));
typedef _Bool M __attribute__((ext_vector_type(4)));
typedef _Bool M8 __attribute__((ext_vector_type(8)));
typedef float F __attribute__((vector_size(16)));
struct S{int a;};
void t(M m,M8 w,V v,F f,int*p,const int*cp,void*vp,int i,struct S*sp,float*fp,V*pv){
	(void)__builtin_masked_load(m);
	(void)__builtin_masked_load(i,p);
	(void)__builtin_masked_load(v,p);
	(void)__builtin_masked_load(m,i);
	(void)__builtin_masked_load(m,pv);
	(void)__builtin_masked_load(m,p,f);
	(void)__builtin_masked_load(w,p,v);
	(void)__builtin_masked_load(m,p,i);
	(void)__builtin_masked_load(m,cp);
	(void)__builtin_masked_load(m,p,v,v);
	(void)__builtin_masked_store(m,v);
	(void)__builtin_masked_store(m,f,p);
	(void)__builtin_masked_store(m,v,cp);
	(void)__builtin_masked_store(w,v,p);
	(void)__builtin_masked_store(m,i,p);
	(void)__builtin_masked_expand_load(m,fp,v);
	(void)__builtin_masked_compress_store(m,p,v);
	(void)__builtin_masked_gather(m,p,v);
	(void)__builtin_masked_gather(m,v,p);
	(void)__builtin_masked_gather(m,f,p);
	(void)__builtin_masked_gather(w,v,p);
	(void)__builtin_masked_gather(m,v,p,f);
	(void)__builtin_masked_scatter(m,v,v,p);
	(void)__builtin_masked_scatter(m,v,f,p);
	(void)__builtin_masked_scatter(m,f,v,p);
	(void)__builtin_masked_scatter(m,v,v,cp);
}
