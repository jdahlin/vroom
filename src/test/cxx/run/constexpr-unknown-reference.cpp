/* cxx-run-flags: -std=c++23 */
/* [expr.const]/5.12 after P2280R4: a reference parameter designates an
   object of unknown origin, which a constant expression may name, take the
   address of and call a member function on that reads nothing; the same
   reference named twice is the same object */
struct Swim {
    constexpr int phelps() { return 28; }
    int coughlin = 12;
};

constexpr int how_many(Swim &swam)
{
    Swim *p = &swam;
    return (p + 1 - 1)->phelps();
}

constexpr bool same(Swim &a, Swim &b) { return &a == &b; }

template <typename T, unsigned long N>
constexpr unsigned long array_size(T (&)[N])
{
    return N;
}

int splash(Swim &swam, const int (&medals)[2])
{
    static_assert(swam.phelps() == 28);
    static_assert((&swam)->phelps() == 28);
    static_assert(how_many(swam) == 28);
    static_assert(same(swam, swam));
    constexpr auto n = array_size(medals);
    return swam.coughlin + static_cast<int>(n);
}

int main()
{
    Swim s;
    int m[2] = {};
    return splash(s, m) != 14;
}
