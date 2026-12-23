/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [basic.def.odr]/5, [temp.inst]/7: a static data member of a class
   template specialization (and a variable template's) is defined where it
   is odr-used, a discarded-value expression too: its dynamic initialization
   runs */
int made[16];
template <int N> struct C {
    int v = N;
    int a[2] = {1, 2};
    C()
    {
        made[N]++;
    }
    int get() const
    {
        return v;
    }
};
template <int N> struct S {
    static inline C<N> m;
};
template <class T> struct U {
    static inline C<3> m;
    static inline C<4> arr[2];
};
template <int N> C<N> vt;
template <class T> int inside()
{
    return T::m.v;
}
void take(const C<8> &) {}
template <int N> struct K {
    static constexpr int k = N;
    static inline const int ci = N;
    static inline int i = N;
};
template <int N> constexpr int tk = N;

void constants()
{
    (void)K<1>::k;
    (void)&K<2>::k;
    (void)K<3>::ci;
    K<4>::i;
    (void)tk<5>;
}

int expected(int i)
{
    if (i == 4)
        return 2;
    if (i == 13 || i == 15)
        return 0;
    return 1;
}

int main()
{
    (void)S<1>::m.v;
    S<2>::m.get();
    (void)&S<5>::m;
    (void)S<6>::m.a[1];
    const C<7> &r = S<7>::m;
    (void)r;
    take(S<8>::m);
    U<int>::m.v;
    (void)U<int>::arr[1];
    (void)vt<9>.v;
    inside<S<10>>();
    S<11> s;
    (void)s.m.v;
    S<12> *p = &s == nullptr ? nullptr : nullptr;
    if (p)
        (void)p->m;
    (void)sizeof(S<13>::m);
    int x = S<14>::m.v;
    constants();
    for (int i = 1; i < 16; i++)
        if (made[i] != expected(i))
            return i;
    return x != 14;
}
