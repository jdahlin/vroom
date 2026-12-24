/* Records of many fields copied from object to object, into and out of a union with a byte. */
extern "C" int printf(const char *, ...);
typedef unsigned long long Word;
struct Rectangle { float l, t, r, b; };
struct Contour { Rectangle rectangle; bool closed; unsigned char direction; Word points, verbs; };
struct Sixteen { int v[16]; };
struct Mixed { char a; short b; int c; double d; float e; char f[3]; bool g; };
template <class T> struct Optional {
    union { char none; T value; };
    bool has;
    Optional() : none('n'), has(false) {}
    Optional(T &&t) : value(static_cast<T &&>(t)), has(true) {}
};
[[gnu::noinline]] Optional<Contour> direct(const float *p, bool c, Word n)
{
    if (n < 4)
        return {};
    return Contour{{p[0], p[1], p[2], p[3]}, c, 1, n, n + 1};
}
[[gnu::noinline]] Optional<Contour> through(const float *p, bool c, Word n)
{
    Optional<Contour> o = direct(p, c, n), q;
    if (!o.has)
        q = o;
    else {
        Contour k = o.value;
        k.rectangle.t = 9;
        k.points *= 2;
        q = Optional<Contour>(static_cast<Contour &&>(k));
    }
    Optional<Contour> last = q;
    last.none += last.has ? 1 : 0;
    return last;
}
[[gnu::noinline]] Sixteen sixteen(int n) { Sixteen s, t; for (int i = 0; i < 16; i++) s.v[i] = i * n; t = s; t.v[3] = 1; Sixteen u = t; u.v[15] = t.v[0] + s.v[3]; return u; }
[[gnu::noinline]] Optional<Mixed> mixed(int n) { if (!n) return {}; Mixed m{char('a' + n), short(n), n * 3, n * .5, float(n), {'x', 'y', char('0' + n)}, n > 1}; Mixed k = m; k.c++; return static_cast<Mixed &&>(k); }

int main()
{
    const float p[] = {1, 2, 3, 4};
    for (int n = 0; n < 6; n++) {
        const Optional<Contour> a = direct(p, n & 1, n), b = through(p, n & 1, n);
        if (a.has)
            printf("%g %g %g %g %d %d %llu %llu|", (double)a.value.rectangle.l, (double)a.value.rectangle.t, (double)a.value.rectangle.r,
                   (double)a.value.rectangle.b, a.value.closed, a.value.direction, a.value.points, a.value.verbs);
        else
            printf("%c|", a.none);
        if (b.has)
            printf("%d %g %g %g %d %d %llu %llu|", b.none, (double)b.value.rectangle.t, (double)b.value.rectangle.r,
                   (double)b.value.rectangle.b, b.value.closed, b.value.direction, b.value.points, b.value.verbs);
        else
            printf("%c|", b.none);
        const Sixteen s = sixteen(n);
        for (int v : s.v)
            printf("%d ", v);
        const Optional<Mixed> m = mixed(n);
        if (m.has)
            printf("%c %d %d %g %g %c%c %d\n", m.value.a, m.value.b, m.value.c, m.value.d, (double)m.value.e, m.value.f[0], m.value.f[2], m.value.g);
        else
            printf("%c\n", m.none);
    }
}
