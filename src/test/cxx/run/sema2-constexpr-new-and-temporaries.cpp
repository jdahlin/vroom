/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.new]/22 with a string literal among the clauses, and
   [class.base.init]/7, a mem-initializer's temporaries, in constant
   expressions: each line has the constant and the same made at run time */
extern "C" int printf(const char *, ...);
template<typename T> constexpr T &&ref(T &&t) { return (T&&)t; }
struct Buf { char buf[64]{}; int n = 0; constexpr void operator+=(char c) { buf[n++] = c; } };
struct A { constexpr A(Buf &buf, char c) : buf(buf), c(c) { buf += c; } constexpr ~A() { buf += c; } constexpr operator bool() const { return true; } Buf &buf; char c; };
#define T(name, ...) constexpr Buf name() { Buf buf; { __VA_ARGS__ B b(buf); } return buf; } constexpr Buf c##name = name();
T(e1, struct B : A { A c, &&d, e; constexpr B(Buf &buf) : A(buf, 'a'), c(buf, 'c'), d(ref(A(buf, 'd'))), e(A(buf, 'e')) { buf += 'b'; } constexpr ~B() { buf += 'b'; } };)
T(e2, struct B : A { union { A f; }; A g; constexpr B(Buf &buf) : A(buf, 'a'), f(buf, 'f'), g(buf, 'g') { buf += 'b'; } constexpr ~B() { buf += 'b'; } };)
T(e3,  union U { constexpr U(Buf &buf) : u(buf, 'u') { buf += 'U'; } constexpr ~U() { u.buf += 'U'; } A u, v; };
    struct B : A { A c, &&d, e; union { A f; }; U u;
      constexpr B(Buf &buf) : A(buf, 'a'), c(buf, 'c'), d(ref(A(buf, 'd'))), e(A(buf, 'e')), f(buf, 'f'), u(buf) { buf += 'b'; }
      constexpr ~B() { buf += 'b'; } };)
void objects(int)
{ printf("%s %s\n%s %s\n%s %s\n", ce1.buf, e1().buf, ce2.buf, e2().buf, ce3.buf, e3().buf); }
template <class T> constexpr T dy(int n, int i) { T *p; if constexpr (sizeof(T)==1) p = new T[n]{"fox"}; else p = new T[n]{1,2,3}; T r = p[i]; delete[] p; return r; }
constexpr char d2(int n, int i) { char *p = new char[n]{"fox"}; char r = p[i]; delete[] p; return r; }
constexpr int d4(int n, int i) { int (*p)[2] = new int[n][2]{{1, 2}, {3, 4}}; int r = p[i][1]; delete[] p; return r; }
constexpr int c4 = d4(3, 0) * 100 + d4(3, 1) * 10 + d4(3, 2);
constexpr char d3(int i) { char *p = new char[5]{"fox"}; char r = p[i]; delete[] p; return r; }
constexpr char c1 = dy<char>(5, 1), c2 = d2(5, 1), c3 = d3(1);
int main(int argc, char **)
{
    objects(argc);
    printf("%d %d\n", c4, d4(2 + argc, 0) * 100 + d4(2 + argc, 1) * 10 + d4(2 + argc, 2)); printf("%d %d %d %d %d %d %d\n", c1, c2, c3, dy<char>(4 + argc, 1), d2(4 + argc, 1), d3(argc), d2(4+argc, 4)); }
