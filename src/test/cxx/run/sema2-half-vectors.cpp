//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// std: c++20
/* cxx-run-flags: -ffp-contract=off */
/* [ext:clang_float16] vectors of _Float16 and __bf16: operators with
   clang's excess precision, comparisons, shuffles, conversions and calls */
extern "C" int printf(const char*, ...);
typedef _Float16 H; typedef __bf16 B;
typedef H H8 __attribute__((vector_size(16)));
typedef B B8 __attribute__((vector_size(16)));
typedef H H4 __attribute__((ext_vector_type(4)));
typedef float F4 __attribute__((ext_vector_type(4)));
typedef int I4 __attribute__((ext_vector_type(4)));
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
static unsigned bits(B h) { return __builtin_bit_cast(unsigned short, h); }
H8 f(H8 a, H8 b) { return a + b * a - b / a; }
B8 g(B8 a, B8 b) { a += b * a; return -a + b; }
B8 g2(B8 a, B8 b) { a = b * a; a -= b * b; return a; }
H8 g3(H8 a, H8 b) { a *= b / a + a; return a; }
struct S { H8 v; }; B8 id(B8 x) { return x; } S sid(S s) { s.v[1] = 3; return s; }
H8 gv = {1,2,3}; 
void show(H8 v) { for (int i = 0; i < 8; i++) printf("%x ", bits(v[i])); printf("\n"); }
void show(B8 v) { for (int i = 0; i < 8; i++) printf("%x ", bits(v[i])); printf("\n"); }
int main() {
  volatile float vf = 1.0f + 1.0f/256;
  H8 a, b; B8 c, d;
  for (int i = 0; i < 8; i++) { a[i] = (H)(vf * (i+1) / 7); b[i] = (H)(vf * (i+3) / 11); c[i] = (B)(vf * (i+2) / 13); d[i] = (B)(vf * (i+5) / 3); }
  show(f(a,b)); show(g(c,d)); show(g2(c,d)); show(g3(a,b)); show(gv); show(-a); show(a + (H)2); show(a * 2);
  auto m = a < b; auto n = c >= d; printf("%d %d %d %d %d\n", (int)m[0], (int)m[7], (int)n[0], (int)sizeof(m), (int)(a == a)[3]);
  auto z = !a; printf("%d\n", (int)z[0]);
  S s{{1,2}}; B8 y = {5,6}; y = id(y); s = sid(s); show(y); show(s.v);
  H8 sh = __builtin_shufflevector(s.v, a, 1,0,3,2,8,9,10,11); show(sh);
  H4 h = {1,2,3,4}; h = h + 1; h[2] = 9; h.w += 1; printf("%x %x %x\n", bits(h.x), bits(h[2]), bits(h.w));
  F4 w = __builtin_convertvector(h, F4); printf("%f %f\n", w[0], w[3]); H4 back = __builtin_convertvector(w, H4); printf("%x\n", bits(back.y));
  I4 ii = {1,-2,3,70000}; H4 fi = __builtin_convertvector(ii, H4); printf("%x %x %x %x\n", bits(fi.x), bits(fi.y), bits(fi.z), bits(fi.w));
}
