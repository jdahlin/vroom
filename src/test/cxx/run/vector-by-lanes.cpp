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

/* two doubles, an inlined call's result on each path, read as one vector behind a call */
[[gnu::noinline]] Rect outside(F4 a, F4 b)
{
    return as<Rect>(a - b);
}
static inline Rect path_result(bool k, F4 a, F4 b)
{
    if (k)
        return outside(b, a);
    return as<Rect>(a * b);
}
[[gnu::noinline]] F4 halves_joined(bool k, F4 a, F4 b)
{
    Rect first = path_result(k, a, b), second = path_result(!k, b, a);
    F4 x = as<F4>(first), y = as<F4>(second);
    I4 less = x < y;
    return (F4)(((I4)x & less) | ((I4)y & ~less));
}
/* what a lambda captured, handed on by value: words copied from object to object */
struct Captured {
    const int *data;
    long count;
    int *sum;
};
template <class Work> static inline void hand_on(Work work)
{
    Work again = work;
    again();
}
[[gnu::noinline]] int captures(const int *data, long count)
{
    int sum = 0;
    Captured c = {data, count, &sum};
    hand_on([c] {
        for (long i = 0; i < c.count; i++)
            *c.sum += c.data[i];
    });
    return sum;
}
[[gnu::noinline]] void words_out(Captured *to, const int *data, long count, int *sum)
{
    Captured c = {data + 1, count * 2, sum};
    *to = c;
}

/* fields of four sizes, built on each path, handed on and returned in memory */
struct Record {
    const float *points;
    long count;
    float weight;
    unsigned char verb;
    bool closed;
};
template <class T> struct Maybe {
    T value;
    bool there;
};
[[gnu::noinline]] Maybe<Record> next_record(const float *p, long n, int verb)
{
    if (verb > 3)
        return {{}, false};
    Record r = {p + n, n, p[1], (unsigned char)verb, n > 2};
    if (verb == 2)
        r = {p, 1, p[0], 9, false};
    Record again = r;
    return {again, true};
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
    for (bool k : both)
        show("joined", as<Rect>(halves_joined(k, a, b)));
    float points[] = {1.5f, 2.5f, 3.5f, 4.5f};
    for (int verb = 1; verb < 5; verb++) {
        Maybe<Record> m = next_record(points, verb, verb);
        if (m.there)
            printf("record %d %ld %g %d %d\n", (int)(m.value.points - points),
                   m.value.count, (double)m.value.weight, m.value.verb,
                   m.value.closed);
        else
            printf("none\n");
    }
    int data[] = {3, 4, 5, 6}, sum = 0;
    Captured c;
    words_out(&c, data, 21, &sum);
    printf("captures %d %d %ld %d\n", captures(data, 4), *c.data, c.count, c.sum == &sum);
    for (int n = 0; n < 4; n++)
        show("loop", as<Rect>(in_a_loop(n, a)));
}
