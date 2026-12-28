//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
//% skip when=os:darwin why=libc++abi has no type_info of _Float16
// std: c++20
/* cxx-run-flags: -fexceptions */
/* [ext:clang_float16] halves in static data, unions, structured bindings,
   new, member pointers and exceptions */
extern "C" int printf(const char*, ...);
typedef _Float16 H; typedef __bf16 B;
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
static unsigned bits(B h) { return __builtin_bit_cast(unsigned short, h); }
H init(int n) { return H(n) / 3; }
H g = init(10); B gb = B(2.0f); H garr[3] = {g, g * 2};
union U { H h; unsigned short u; B b; };
struct P { H x; B y; H z[2]; };
thread_local H tl = 3;
H& ref(H& h) { return h; }
int main() {
  H a = g; auto l = [a]() mutable { a += gb; return a; }; printf("%x %x %x %x %x\n", bits(g), bits(gb), bits(l()), bits(garr[1]), bits(garr[2]));
  U u; u.u = 0x3c00; printf("%x ", bits(u.h)); u.b = B(2); printf("%x\n", u.u);
  P p{1.5f16, B(2.5f), {3, 4}}; auto [x,y,z] = p; auto& [rx, ry, rz] = p; rx += 1; printf("%x %x %x %x\n", bits(x), bits(y), bits(z[1]), bits(p.x));
  H* n = new H[3]; n[0] = 1; n[1] = 2; n[2] = 0; B* m = new B(B(7)); printf("%x %x %x\n", bits(n[0]+n[1]), bits(n[2]), bits(*m)); delete[] n; delete m;
  tl += 0.5f16; printf("%x\n", bits(tl));
  H q = 1; ref(q) += 2; ++ref(q); (q = 5) += 1; printf("%x\n", bits(q));
  H P::*pm = &P::x; p.*pm *= 2; printf("%x\n", bits(p.*pm));
  try { throw B(5); } catch (B e) { printf("c %x\n", bits(e)); }
  try { throw H(6); } catch (const H& e) { printf("c %x\n", bits(e)); }
  for (H i = 0; i < 2; i += 0.5f16) printf("%x ", bits(i));
  int c = 0; H w = 0.0f16; while (w++ < 3) c++; printf("\n%d %d %d\n", c, (int)!w, q ? 1 : 0);
}
