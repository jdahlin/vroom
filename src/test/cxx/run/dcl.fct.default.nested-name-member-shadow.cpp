// [basic.lookup.qual]/1: the name before a :: in a default argument is
// looked up as a namespace or type, so a member function or a parameter of
// the same name is not named ([dcl.fct.default]/9).

namespace base {
struct region {
    int size = 7;
};
inline int twice(int v)
{
    return 2 * v;
}
} // namespace base

struct cage {
    int base() const
    {
        return 100;
    }
    int reserve(base::region r = base::region()) const
    {
        return r.size + base();
    }
    static int scaled(int base = base::twice(4))
    {
        return base;
    }
};

int main()
{
    cage c;
    if (c.reserve() != 107)
        return 1;
    if (c.reserve(base::region{1}) != 101)
        return 2;
    if (cage::scaled() != 8)
        return 3;
    return 0;
}
