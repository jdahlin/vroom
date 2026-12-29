//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// std: c++20
/* [ext:clang_float16] atomic _Float16 and __bf16 objects, their operations,
   varargs, template arguments and class conversions */
extern "C" int printf(const char*, ...);
extern "C" int puts(const char*);
typedef _Float16 H; typedef __bf16 B;
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
static unsigned bits(B h) { return __builtin_bit_cast(unsigned short, h); }
_Atomic(H) ah; _Atomic(B) ab; _Atomic H xh; _Atomic(B) xb;
struct S { operator H() const { return 2.5f16; } };
template<H V, B W> struct T { static H h() { return V; } static B b() { return W; } };
H v(int n, ...) { __builtin_va_list ap; __builtin_va_start(ap, n); H r = 0; while (n--) r += __builtin_va_arg(ap, H); __builtin_va_end(ap); return r; }
B w(int n, ...) { __builtin_va_list ap; __builtin_va_start(ap, n); B r = 0; while (n--) r += __builtin_va_arg(ap, B); __builtin_va_end(ap); return r; }
constexpr H ce(H a) { a += 1; ++a; a *= 3; return a; }
int main() {
  ah = 1.5f16; ah += 2; ah -= 0.5f16; printf("%x %x\n", bits(H(ah)), bits(__c11_atomic_exchange(&ah, 4, 5)));
  H e = 4; bool ok = __c11_atomic_compare_exchange_strong(&ah, &e, 5, 5, 5); printf("%d %x\n", ok, bits(H(ah)));
  ab = B(1.5f); ab += B(2.0f); printf("%x %x\n", bits(B(ab)), bits(__c11_atomic_exchange(&ab, B(4.0f), 5)));
  xh = 1; xh += 3; xh *= 2; ++xh; xh++; printf("%x\n", bits(xh));
  xb = B(1.0f); xb += B(3.0f); xb *= B(2.0f); ++xb; xb--; printf("%x\n", bits(xb));
  H a = __atomic_load_n(&e, __ATOMIC_SEQ_CST); printf("%x\n", bits(a));
  S s; printf("%x %x %d\n", bits(H(s) + 1.0f16), bits(-H(s)), H(s) < 3.0f16);
  printf("%x %x\n", bits(T<1.5f16, B(2.0f)>::h()), bits(T<1.5f16, B(2.0f)>::b()));
  printf("%x %x\n", bits(v(10, H(1),H(2),H(3),H(4),H(5),H(6),H(7),H(8),H(9),H(10))), bits(w(2, B(1.5f), B(2.25f))));
  static_assert(ce(1.5f16) == 10.5f16); static_assert(sizeof(H)==2 && alignof(B)==2 && sizeof(H[3])==6);
  H hs[] = {1, 2.5, 3}; for (H x : hs) printf("%x ", bits(x)); puts("");
}
