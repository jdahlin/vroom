/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:calls]: what a call passes beside its arguments, and where: the
   result's address, the object, the VTT, the sizes of pass_object_size
   parameters, and what goes through the ellipsis.  (Made in two halves by
   two compilers: -DCALLER and -DCALLEE.) */
#include <stdarg.h>

#define SIZED(kind) __attribute__((pass_object_size(kind)))

struct Empty {};
struct Pair {
    long a, b;
};
struct Mixed {
    double d;
    int i;
};
struct Large {
    long v[5];
};
struct Counted {
    static int live;
    int n;
    Counted(int n);
    Counted(const Counted &other);
    ~Counted();
};
#ifndef CALLER
int Counted::live = 0;
Counted::Counted(int n) : n(n)
{
    live++;
}
Counted::Counted(const Counted &other) : n(other.n)
{
    live++;
}
Counted::~Counted()
{
    live--;
}
#endif

/* the result's address, the object, a size in the middle, memory, pieces */
struct Object {
    int base;
    Large large(Empty, char *const text SIZED(0), Large in, Mixed m, Counted c);
    Counted counted(Counted c, char *const text SIZED(0), int last);
};
#ifndef CALLER
Large Object::large(Empty, char *const text SIZED(0), Large in, Mixed m, Counted c)
{
    return {{base, static_cast<long>(__builtin_object_size(text, 0)), in.v[4],
             static_cast<long>(m.d) + m.i, c.n}};
}
Counted Object::counted(Counted c, char *const text SIZED(0), int last)
{
    return Counted(base + c.n + last +
                   static_cast<int>(__builtin_object_size(text, 0)));
}
#endif

/* the VTT, before a constructor's parameters */
struct Root {
    int root = 1;
    virtual ~Root()
    {
    }
};
struct Middle : virtual Root {
    long seen;
    Middle(char *const text SIZED(0), Pair p, Counted c, Large in);
    virtual Large twice(Large in, Counted c, Mixed m, Empty, int last);
};
#ifndef CALLER
Middle::Middle(char *const text SIZED(0), Pair p, Counted c, Large in)
    : seen(static_cast<long>(__builtin_object_size(text, 0)) + p.a * p.b +
           c.n + in.v[0])
{
    root += 1;
}
Large Middle::twice(Large in, Counted c, Mixed m, Empty, int last)
{
    return {{in.v[0], c.n, m.i, last, root}};
}
#endif

/* a thunk passes on what came */
struct First {
    virtual int first()
    {
        return 1;
    }
    long padding = 3;
};
struct Second {
    virtual Large twice(Large in, Counted c, Mixed m, Empty, int last) = 0;
};
struct Whole : First, Second, Middle {
    Whole(char *const text SIZED(0));
    Large twice(Large in, Counted c, Mixed m, Empty, int last) override;
};
#ifndef CALLER
Whole::Whole(char *const text SIZED(0)) : Middle(text, {3, 4}, 5, {{6}})
{
}
Large Whole::twice(Large in, Counted c, Mixed m, Empty e, int last)
{
    Large out = Middle::twice(in, c, m, e, last);
    out.v[4] += padding;
    return out;
}
#endif

/* past the parameters */
long through(Pair first, char *const text SIZED(0), int count, ...);
#ifndef CALLER
long through(Pair first, char *const text SIZED(0), int count, ...)
{
    va_list list;
    va_start(list, count);
    long sum = first.a + static_cast<long>(__builtin_object_size(text, 0));
    for (int i = 0; i < count; i++) {
        Pair p = va_arg(list, Pair);
        Mixed m = va_arg(list, Mixed);
        Large l = va_arg(list, Large);
        sum += p.b * 10 + static_cast<long>(m.d) + m.i + l.v[4];
    }
    va_end(list);
    return sum;
}
#endif

/* the right operand first ([expr.ass]/1), once, whatever its pieces */
struct Target {
    int state = 0;
    Target &operator=(Empty);
    Target &operator+=(Pair p);
    Target &operator-=(Counted c);
};
#ifndef CALLER
Target &Target::operator=(Empty)
{
    state++;
    return *this;
}
Target &Target::operator+=(Pair p)
{
    state += static_cast<int>(p.a * p.b);
    return *this;
}
Target &Target::operator-=(Counted c)
{
    state -= c.n;
    return *this;
}
#endif

#ifndef CALLEE
static int order[6], made;
static Target target;
static Target &left()
{
    order[made++] = 1;
    return target;
}
static Empty empty()
{
    order[made++] = 2;
    return {};
}
static Pair pair()
{
    order[made++] = 3;
    return {2, 5};
}

int main()
{
    char text[7];
    Object o{2};
    Large l = o.large({}, text, {{0, 0, 0, 0, 9}}, {4.0, 5}, 11);
    if (l.v[0] != 2 || l.v[1] != 7 || l.v[2] != 9 || l.v[3] != 9 ||
        l.v[4] != 11)
        return 1;
    if (o.counted(20, text, 100).n != 129)
        return 2;
    {
        Whole w(text);
        if (w.seen != 7 + 12 + 5 + 6 || w.root != 2)
            return 3;
        Second &second = w;
        Middle &middle = w;
        for (int i = 0; i < 2; i++) {
            Large r;
            if (i)
                r = second.twice({{1}}, 2, {0.0, 3}, {}, 4);
            else
                r = middle.twice({{1}}, 2, {0.0, 3}, {}, 4);
            if (r.v[0] != 1 || r.v[1] != 2 || r.v[2] != 3 || r.v[3] != 4 ||
                r.v[4] != 5)
                return 4;
        }
        Middle m(text, {1, 1}, 1, {{1}});
        if (m.seen != 10)
            return 5;
    }
    if (through({1, 0}, text, 2, Pair{0, 1}, Mixed{2.0, 3},
                Large{{0, 0, 0, 0, 4}}, Pair{0, 5}, Mixed{6.0, 7},
                Large{{0, 0, 0, 0, 8}}) != 8 + 19 + 71)
        return 6;
    left() = empty();
    left() += pair();
    target -= Counted(1);
    if (made != 4 || order[0] != 2 || order[1] != 1 || order[2] != 3 ||
        order[3] != 1 || target.state != 10)
        return 7;
    if (Counted::live)
        return 8;
    return 0;
}
#endif
