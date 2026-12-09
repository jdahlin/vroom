// [class.copy.elision]/1.1: a returned variable declared in an inner block,
// built in the result object, of a class without a destructor
/* cxx-run-vflags: -fvir-cxx=only */
struct Head {
    long first, second;
    Head(long a, long b) : first(a), second(b) {}
};

__attribute__((noinline)) Head find(volatile long *p)
{
    for (;;) {
        Head h(p[0], p[1]);
        if (h.first < 0) {
            p[0] = -h.first;
            continue;
        }
        return h;
    }
}

__attribute__((always_inline)) inline Head inner(long v)
{
    if (v > 0) {
        Head h(v, v + 1);
        return h;
    }
    Head other(0, 0);
    return other;
}

int main()
{
    volatile long values[2] = {-5, 7};
    Head h = find(values);
    if (h.first != 5 || h.second != 7)
        return 1;
    Head i = inner(3);
    return i.first != 3 || i.second != 4;
}
