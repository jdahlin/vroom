/* [abi:vcall.implementation], [class.virtual]/8: a thunk of a variadic
   function: `this` moved by a constant or through a virtual base, a covariant
   result, a result in memory and one with a destructor */
#define va_list __builtin_va_list
#define va_start __builtin_va_start
#define va_arg __builtin_va_arg
#define va_end __builtin_va_end
struct Counted { static int alive; int v; Counted(int v) : v(v) { alive++; } Counted(const Counted &o) : v(o.v) { alive++; } ~Counted() { alive--; } };
int Counted::alive;
struct Pad { virtual void pad() {} long p = 1; };
struct Root { virtual int sum(int n, ...) = 0; virtual double real(const char *kinds, ...) = 0; long r = 2; };
struct Left { virtual Left *self(int n, ...) { return this; } virtual Left &ref(int n, ...) { return *this; } long l = 3; };
struct Big { long long a, b, c, d; };
struct Makes { virtual Big big(int n, ...) = 0; virtual Counted counted(int n, ...) = 0; long m = 4; };
struct D : Pad, virtual Root, Left, Makes {
  int own = 40;
  int sum(int n, ...) override { static int calls; calls++; va_list ap; va_start(ap, n); int s = own; for (int i = 0; i < n; i++) s += va_arg(ap, int); va_end(ap); return s * 1000 + calls; }
  double real(const char *kinds, ...) override { va_list ap; va_start(ap, kinds); double s = own; for (; *kinds; kinds++) if (*kinds == 'd') s += va_arg(ap, double); else s += va_arg(ap, int); va_end(ap); return s; }
#ifndef _WIN32 /* (cl: "covariant returns [...] not supported for varargs functions") */
  D *self(int n, ...) override { Counted here(n); va_list ap; va_start(ap, n); int give = va_arg(ap, int); va_end(ap); if (n == 1) return nullptr; if (give) return this; return nullptr; }
  D &ref(int n, ...) override { return *this; }
#endif
  Big big(int n, ...) override { va_list ap; va_start(ap, n); long long x = va_arg(ap, long long); va_end(ap); auto add = [this, x](int k) { return own + x + k; }; return {add(0), add(1), add(2), n}; }
  Counted counted(int n, ...) override { Counted made(own + n); return made; }
};
struct E : D { long e = 5; };
int main() {
  E e; D &d = e; Root &r = e; Left &l = e; Makes &m = e;
  if (r.sum(3, 1, 2, 3) != 46001 || d.sum(1, 2) != 42002 || r.sum(0) != 40003) return 1;
  if (r.real("dididddddddd", 1.0, 2, 3.0, 4, 1., 1., 1., 1., 1., 1., 1., 1.) != 58.0) return 2;
#ifndef _WIN32
  if (l.self(2, 1) != &l || l.self(2, 0) || l.self(1, 1)) return 3;
#endif
  if (&l.ref(1, 2) != &l) return 4;
  Big b = m.big(9, 100LL); if (b.a != 140 || b.b != 141 || b.c != 142 || b.d != 9) return 5;
  if (m.counted(2, 3).v != 42) return 6;
  if (Counted::alive) return 7;
  return 0;
}
