// [dcl.type.cv]/5: a volatile vector object, initialized, copied from and assigned
/* cxx-run-requires: cpu=x86_64 */
#include <xmmintrin.h>
template <class T> void use(const T &) {}
float f[4] __attribute__((aligned(16))) = {1, 2, 3, 4};
int main() {
  volatile auto xmm = _mm_load_ps(f);
  use(xmm);
  volatile __m128 y = xmm;
  y = _mm_add_ps(y, xmm);
  __m128 z = y;
  float out[4] __attribute__((aligned(16)));
  _mm_store_ps(out, z);
  return out[0] == 2 && out[3] == 8 ? 0 : 1;
}
