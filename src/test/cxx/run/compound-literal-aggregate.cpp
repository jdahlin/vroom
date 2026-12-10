/* cxx-run-flags: -std=c++98 */
/* [ext:gnu_compound_literals] of aggregate and scalar types */
extern "C" int printf(const char *, ...);

struct P {
    int x, y;
};

int sum(P p) { return p.x + p.y; }
int by_ref(const P &p) { return p.x * p.y; }

template <class T> int make(int a, int b)
{
    T t = (T){a, b};
    return t.x * 10 + t.y;
}

int main()
{
    P p = (P){1, 2};
    int s = 0;
    for (int i = 0; i < 3; i++)
        s += sum((P){i, p.y});
    printf("%d %d %d %d %d %d\n", p.x, s, make<P>(5, 6), (int){7},
           by_ref((P){3, 4}), (P){8, 9}.y);
    return 0;
}
