//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// std: c++20
/* [ext:clang_atomic] the atomic fetch operations of a _Float16 */
extern "C" int printf(const char*, ...);
typedef _Float16 H; typedef __bf16 B;
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
int main() {
  _Atomic(H) a; a = 1.0f16; H o = __c11_atomic_fetch_add(&a, 2.0f16, 5); H o2 = __c11_atomic_fetch_sub(&a, 0.5f16, 5);
  printf("%x %x %x\n", bits(o), bits(o2), bits(a));
  H x = 1; H p = __atomic_fetch_add(&x, 2.0f16, 5); H q = __atomic_add_fetch(&x, 1.5f16, 5); printf("%x %x %x\n", bits(p), bits(q), bits(x));
}
