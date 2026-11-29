// [dcl.type.class.deduct]/1: a placeholder for a deduced class type with
// other decl-specifiers or several declarators is deduced too (not as auto),
// and a template parameter declared with one is mangled with the
// template's name.
extern "C" int printf(const char *, ...);

template <class T> struct W {
    T v;
    constexpr W(T x) : v(x * 2) {}
};

template <int N> struct Str {
    char s[N];
    constexpr Str(const char (&a)[N])
    {
        for (int i = 0; i < N; i++)
            s[i] = a[i];
    }
};

template <Str s> void show() { printf("%s %d\n", s.s, (int)sizeof(s)); }

static W global_w{3};
const W global_c = 4;
constexpr W global_k(5);

int main()
{
    static W a{3};
    const W b{(char)4};
    constexpr W c(5);
    W d{6}, e{7};
    printf("%d %d %d %d %d\n", a.v, b.v, c.v, d.v, e.v);
    printf("%d %d %d %d %d\n", (int)sizeof(a), (int)sizeof(b),
           (int)__is_class(decltype(c)), (int)__is_class(decltype(d)),
           (int)__is_class(decltype(e)));
    printf("%d %d %d\n", global_w.v, global_c.v, global_k.v);
    show<Str{"hello"}>();
    show<Str{""}>();
}
