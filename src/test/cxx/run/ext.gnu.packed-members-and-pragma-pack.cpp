//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [ext:gnu_attributes] packed on classes, templates and members, #pragma
// pack, and accesses of the members they misalign.
#pragma pack(push, 2)
struct P2 { char c; int i; double d; };
struct P2b : P2 { char e; long long l; };
#pragma pack(pop)
struct N { char c; int i; };
template <class T, int A> struct __attribute__((packed)) TP { char c; T t; alignas(A) int z; };
struct M { char c; int i __attribute__((packed)); short s; };
struct __attribute__((packed)) Big { char c; int a[8]; N n; const char *s; };
struct Q { int x; } ;
typedef struct { char c; int i; } __attribute__((packed)) TD;
struct RefP { char c; int &r; RefP(int &q) : c(1), r(q) {} } __attribute__((packed));
#pragma pack(1)
template <class T> struct Later { char c; T t; };
union U { char c; long long l; };
#pragma pack()
__attribute__((noinline)) long long sum(const Big &b) { long long s = 0; for (int i = 0; i < 8; i++) s += b.a[i]; return s + b.n.i + b.s[0]; }
__attribute__((noinline)) void fill(Big &b) { for (int i = 0; i < 8; i++) b.a[i] = i; b.n.i = 5; b.n.c = 1; b.s = "a"; }
__attribute__((noinline)) Big pass(Big b, TD t) { b.a[0] += t.i; return b; }
TD global = {1, 77};
constexpr TD ct = {2, 88};
static_assert(ct.i == 88);
int main() {
  using X = TP<long long, 4>;
  using Y = TP<N, 16>;
#define P(T, S, A) static_assert(sizeof(T) == S && alignof(T) == A)
  P(P2, 14, 2);
  P(P2b, 24, 2);
  P(N, 8, 4);
  P(M, 8, 2);
  P(Big, 49, 1);
  P(TD, 5, 1);
  P(RefP, 9, 1);
  P(Later<int>, 5, 1);
  P(U, 8, 1);
  P(X, 16, 4);
  P(Y, 32, 16);
  Big b; b.c = 0; fill(b);
  TD t = {3, 4}; Big c = pass(b, t); Big d; d = c; 
  int q = 6; RefP r(q); r.r = 9;
  X x; x.t = 1ll << 40; x.z = 3;
  P2b e; e.l = 5; e.d = 2.5; e.i = 7;
  if (sum(d) != 28 + 4 + 5 + 97 || x.t != 1ll << 40 || q != 9)
    return 1;
  return e.l + e.d + e.i + x.z + global.i + ct.i != 182.5;
}
