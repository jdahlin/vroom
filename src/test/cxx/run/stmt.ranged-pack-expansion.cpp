/* [stmt.ranged]/1 with [temp.variadic]/5: the range of a range-based for is a
   braced-init-list that holds a pack expansion (libc++abi's anyWantNewline). */
namespace std {
template <typename T> struct initializer_list {
    const T *first;
    unsigned long length;
    const T *begin() const { return first; }
    const T *end() const { return first + length; }
};
}

static int pick(int v) { return v; }
static int pick(const char *) { return 0; }

template <typename... Ts> static int count_true(Ts... vs)
{
    int n = 0;
    for (bool b : {pick(vs)...})
        if (b)
            n++;
    return n;
}

template <typename... Ts> static int sum(Ts... vs)
{
    int s = 0;
    for (auto x : {pick(vs)..., 100})
        s += x;
    return s;
}

int main()
{
    if (count_true(1, 0, 2, "x", 3) != 3)
        return 1;
    if (sum(1, 2, 3) != 106)
        return 2;
    return 0;
}
