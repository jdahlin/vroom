/* cxx-run-flags: -std=c++20 -fsema2 */
/* [stmt.ranged]/1.3, [temp.dep]/2: in a member of the current
   instantiation the range-for calls begin and end members only when both
   are found, argument-dependent ones otherwise, and waits for the
   specialization where the calls do */
namespace n {
static int values[3] = {1, 2, 3};

template <class T> struct OnlyBegin {
    auto begin()
    {
        return static_cast<T *>(nullptr);
    }
    int sum()
    {
        int total = 0;
        for (int x : *this)
            total += x;
        return total;
    }
};
template <class T> int *begin(OnlyBegin<T> &)
{
    return values;
}
template <class T> int *end(OnlyBegin<T> &)
{
    return values + 3;
}

template <class T> struct NoMembers {
    int sum()
    {
        int total = 0;
        for (auto [x, y] : *this)
            total += x + y;
        return total;
    }
};
struct Two {
    int x, y;
};
static Two twos[2] = {{4, 0}, {4, 1}};
template <class T> Two *begin(NoMembers<T> &)
{
    return twos;
}
template <class T> Two *end(NoMembers<T> &)
{
    return twos + 2;
}

template <class T> struct Members {
    T *begin()
    {
        return values;
    }
    T *end()
    {
        return values + 2;
    }
    int sum()
    {
        int total = 0;
        for (auto x : *this)
            total += x;
        return total;
    }
};
template <class T> struct Templated {
    template <class U = T> U *begin()
    {
        return values;
    }
    template <class U = T> U *end()
    {
        return values + 1;
    }
    int sum()
    {
        int total = 0;
        for (auto x : *this)
            total += x;
        return total;
    }
};
} // namespace n

/* [dcl.struct.bind]: of one identifier */
struct One {
    int only;
};
static One ones[2] = {{4}, {5}};

int main()
{
    n::OnlyBegin<int> a;
    n::NoMembers<int> b;
    n::Members<int> c;
    n::Templated<int> d;
    int single = 0;
    for (auto [y] : ones)
        single += y;
    return a.sum() + b.sum() + c.sum() + d.sum() + single - 28;
}
