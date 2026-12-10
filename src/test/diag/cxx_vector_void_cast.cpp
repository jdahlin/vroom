/* [expr.static.cast]/6: a vector value cast to void; [ext:clang_ext_vector_type]
   a static_cast between ext vectors of different types is not allowed */
/* diag-differs: clang words it "static_cast from ... to ... is not allowed" */
typedef int v4 __attribute__((vector_size(16)));
typedef long long ll2e __attribute__((ext_vector_type(2)));
typedef char c16e __attribute__((ext_vector_type(16)));
void f(v4 a, v4 b, ll2e e) {
  (void)(a == b);
  static_cast<void>(a);
  (void)(c16e)e;
  (void)static_cast<c16e>(e);
}
