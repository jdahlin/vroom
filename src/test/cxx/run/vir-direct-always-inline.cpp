// [ext:gnu_attributes] [stmt.dcl]/3: the statics of an always_inline function
// are one object in every copy of its body and in the function called
/* cxx-run-vflags: -fvir-cxx=only */
struct S {
    int n;
    S();
};
int made;
S::S() : n(40) { made++; }

__attribute__((always_inline)) inline int count()
{
    static int calls;
    static S s;
    static const int table[3] = {1, 2, 3};
    return ++calls + s.n + table[0] - 1;
}

__attribute__((always_inline)) inline unsigned long size_of(const char *p)
{
    if (__builtin_constant_p(p[0]))
        return 1;
    return __builtin_object_size(p, 0) != 0;
}

template <class T> __attribute__((always_inline)) inline int each()
{
    static int calls;
    return ++calls;
}

int constructed, copied, moved, destroyed;
struct R {
    int n;
    R(int v) : n(v) { constructed++; }
    R(const R &o) : n(o.n) { copied++; }
    R(R &&o) : n(o.n) { moved++; }
    ~R() { destroyed++; }
};

__attribute__((always_inline)) inline R direct(int v) { return R(v); }
__attribute__((always_inline)) inline R named(int v)
{
    R r(v);
    if (v > 100)
        return r;
    r.n++;
    return r;
}
__attribute__((always_inline)) inline R either(bool which, int v)
{
    R x(v), y(v + 1);
    if (which)
        return x;
    return y;
}
__attribute__((noinline)) int results(volatile int v)
{
    R a = direct(v);
    R b = named(v);
    R c = either(v > 0, v);
    return a.n + b.n + c.n + named(v).n + direct(v).n;
}

__attribute__((always_inline)) inline R jumping(int times)
{
back:;
    R r(times);
    if (--times > 0)
        goto back;
    return r;
}
/* the caller's jump has nothing of the body's to destroy */
__attribute__((noinline)) int jumps(volatile int n)
{
    int sum = 0;
again: {
    R x = named(1);
    sum += x.n;
}
    if (--n > 0)
        goto again;
    return sum + jumping(3).n;
}

__attribute__((always_inline)) inline int taking(R r, const R &by_reference,
                                                  int extra)
{
    return r.n + by_reference.n + extra;
}
__attribute__((noinline)) int parameters(int v)
{
    R kept(v);
    int sum = taking(kept, kept, 1);
    sum += taking(R(v + 1), R(v + 2), 2);
    return sum;
}

__attribute__((noinline)) int first() { return count(); }
__attribute__((noinline)) int second() { return count(); }

int main()
{
    int (*volatile called)() = count;
    char c[4] = {};
    if (first() != 41 || second() != 42 || called() != 43 || made != 1)
        return 1;
    if (each<int>() != 1 || each<int>() != 2 || each<char>() != 1)
        return 2;
    if (results(5) != 5 + 6 + 5 + 6 + 5)
        return 3;
    if (constructed != 6 || copied != 0 || moved != 1 || destroyed != 7)
        return 4;
    constructed = copied = moved = destroyed = 0;
    if (jumps(3) != 7 || constructed != 6 || destroyed != 6)
        return 5;
    constructed = copied = moved = destroyed = 0;
    /* (the variable, the temporary bound to the reference and the one that
       is the parameter: three made; the copy; four destroyed) */
    if (parameters(5) != 5 + 5 + 1 + 6 + 7 + 2 || constructed != 3 ||
        copied != 1 || destroyed != 4)
        return 6;
    return size_of(c) != 1;
}
