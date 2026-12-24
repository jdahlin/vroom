/* 16 bytes written as a vector on several paths and read by lanes, or with a lane written between
   (vir/pass/slot-lanes.cpp): returned as a class of floats, in a loop, as integers, in an array. */
typedef float F4 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
extern "C" int printf(const char *, ...);

struct Rect {
    float left, top, right, bottom;
};
template <class To, class From> static inline To as(const From &from)
{
    To to;
    static_assert(sizeof to == sizeof from);
    __builtin_memcpy(&to, &from, sizeof to);
    return to;
}
[[gnu::noinline]] Rect chosen(int which, F4 a, F4 b)
{
    Rect r;
    if (which == 0)
        r = as<Rect>(a + b);
    else if (which == 1)
        r = as<Rect>(a * b);
    else
        r = as<Rect>(a - b);
    return r;
}
[[gnu::noinline]] float one_member(bool k, F4 a, F4 b)
{
    Rect r = as<Rect>(a);
    if (k)
        r = as<Rect>(b);
    return r.bottom * 10 + r.top;
}
/* a member changes on one path, the whole is read behind it */
[[gnu::noinline]] F4 member_written(bool k, F4 a, float x)
{
    Rect r = as<Rect>(a);
    if (k)
        r.right = x;
    return as<F4>(r) + a;
}
[[gnu::noinline]] F4 in_a_loop(int n, F4 a)
{
    Rect r = as<Rect>(a);
    F4 sum = {};
    for (int i = 0; i < n; i++) {
        r.top += 1;
        sum += as<F4>(r);
        if (i % 2)
            r.bottom = sum[0];
    }
    return sum;
}
[[gnu::noinline]] double doubles(bool k, D2 a, D2 b)
{
    struct Two {
        double x, y;
    } t = as<Two>(a);
    if (k)
        t = as<Two>(b);
    return t.x * 100 + t.y;
}
[[gnu::noinline]] int integers(bool k, I4 a, I4 b)
{
    struct Four {
        int v[4];
    } t = as<Four>(a);
    if (k)
        t = as<Four>(b);
    return t.v[0] - t.v[1] * 3 + t.v[2] * 5 - t.v[3] * 7;
}
[[gnu::noinline]] float two_of_them(bool k, F4 a, F4 b)
{
    Rect r[2] = {as<Rect>(a), as<Rect>(b)};
    if (k) {
        r[0] = as<Rect>(b * 2);
        r[1] = as<Rect>(a * 3);
    }
    return r[0].left + r[1].bottom * 100;
}

void show(const char *name, Rect r)
{
    printf("%s %g %g %g %g\n", name, r.left, r.top, r.right, r.bottom);
}
int main()
{
    const F4 a = {1, 2, 3, 4}, b = {5, 6, 7, 8};
    const bool both[] = {false, true};
    for (int which = 0; which < 3; which++)
        show("chosen", chosen(which, a, b));
    for (bool k : both) {
        printf("member %g\n", one_member(k, a, b));
        show("written", as<Rect>(member_written(k, a, 0.5f)));
        printf("doubles %g\n", doubles(k, D2{1, 2}, D2{3, 4}));
        printf("integers %d\n", integers(k, I4{1, 2, 3, 4}, I4{9, 8, 7, 6}));
        printf("two %g\n", two_of_them(k, a, b));
    }
    for (int n = 0; n < 4; n++)
        show("loop", as<Rect>(in_a_loop(n, a)));
}
