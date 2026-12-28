//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// std: c++20
/* [ext:clang_fp_eval_method] where _Float16 and __bf16 arithmetic is rounded:
   a hash of many results, clang's (arm64's differs where _Float16 keeps no
   excess) */
extern "C" int printf(const char*, ...);
typedef _Float16 H; typedef __bf16 B;
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
static unsigned bits(B h) { return __builtin_bit_cast(unsigned short, h); }
H f1(B a, B b, H h) { return (a*b) + h; }
B f2(B a, H h) { a += h; return a; }
B f3(B a, H h1, H h2) { a += h1 * h2; return a; }
H f4(H a, B b) { a += b * b; return a; }
B f5(B a, B b) { a += b * b; return a; }
B g1(B a, B b, B c) { return a+b+c; }
H g2(H a, H b, H c) { return a+b+c; }
B g3(B a, B b, B c) { B r = a*b; r += c; return -(a*b)+c + r; }
B h1(B a, H b) { a -= b; a *= b; a /= b; a++; --a; return a; }
int main(){ volatile float vf = 1.0f + 1.0f/256; volatile float vg = 1.0f + 1.0f/1024;
 unsigned acc = 0; for (int i = 0; i < 4000; i++) { B a = (B)(vf * (i % 37) / 7), b = (B)(vg * (i % 53) / 11), c = (B)(vf * (i%13)); H x = (H)(vg * (i % 41) / 9), y = (H)(vf * (i % 29)/13);
 acc = acc*31 + bits(f1(a,b,x)); acc = acc*31 + bits(f2(a,x)); acc = acc*31 + bits(f3(a,x,y)); acc = acc*31 + bits(f4(x,a)); acc = acc*31 + bits(f5(a,b)); acc = acc*31 + bits(g1(a,b,c)); acc = acc*31 + bits(g2(x,y,x)); acc = acc*31 + bits(g3(a,b,c)); acc = acc*31 + bits(h1(a, y + 1)); }
 printf("%08x\n", acc); }
