/* [ext:gnu_vector_size] a scalar E1 op= a vector E2: E1 op E2 is a vector,
   which E1 cannot be assigned from; the other way the scalar is splat */
/* diag-differs: clang words it "assigning to 'unsigned int' from incompatible type" */
typedef unsigned v2u __attribute__((vector_size(8)));
void f(unsigned ua, v2u v) {
  v += ua;
  ua += v;
  ua <<= v;
}
