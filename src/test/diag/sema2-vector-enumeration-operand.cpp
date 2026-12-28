/* diag-vxx-flags: -ferror-limit=0 -std=c++20 -Wno-unused-value */
/* [ext:gnu_vector_size]: an enumeration's value is no scalar operand of a
   vector operator, but a count of a shift.  The lines are clang's. */
typedef int v4i __attribute__((vector_size(16)));
typedef long v2l __attribute__((vector_size(16)));
typedef float v4f __attribute__((vector_size(16)));
typedef char v16c __attribute__((vector_size(16)));
typedef int e4i __attribute__((ext_vector_type(4)));
typedef float e4f __attribute__((ext_vector_type(4)));
enum C : char { c0 }; enum U { u0, u1 = 15 }; enum I { i0 = -1 }; enum class K { k }; enum L : long { l0, l1 = 1L << 40 };
void f(v4i vi, v2l vl, v4f vf, v16c vc, e4i ei, e4f ef, C c, U u, I i, K k, L l) {
  (void)(vi + c);
  (void)(vi + u);
  (void)(vi + i);
  (void)(vi + k);
  (void)(vi + l);
  (void)(vl + c);
  (void)(vl + i);
  (void)(vf + c);
  (void)(vf + i);
  (void)(vc + c);
  (void)(vc + i);
  (void)(vc + u1);
  (void)(vi + c0);
  (void)(ei + c);
  (void)(ei + i);
  (void)(ei + k);
  (void)(ei + l);
  (void)(ef + i);
  vi += i;
  i + vi;
  vi << i;
  i << vi;
  ei << i;
  vi && i;
  vi == l0;
  vl == l0;
  vl & l;
  vi ? i : vi;
  vi ? i : i;
  vi += c;
  vi << k;
}
