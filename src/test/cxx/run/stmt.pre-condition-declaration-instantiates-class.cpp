// [stmt.pre]/4, [dcl.type.class.deduct]: the variable declared by a condition
// is the one the condition names, also when its initializer is the first use
// that instantiates a class (a deduced one: LLVM's EXPECT_EQ(x,
// xxh3_64bits(ArrayRef(a, n))) in a gtest condition declaration), whose
// members (here a typedef) are declared after the variable.
typedef unsigned long size_t;

template <typename T> struct Span {
    using difference_type = long;
    const T *data;
    size_t length;
    Span(const T *p, size_t n) : data(p), length(n) {}
};
template <typename T> Span(const T *, size_t) -> Span<T>;

static size_t count(const unsigned char *, size_t n)
{
    return n;
}

static size_t count(Span<unsigned char> s)
{
    return count(s.data, s.length);
}

static int check(unsigned char *a)
{
    if (const bool same = (count(Span(a, size_t(3))) == 3))
        return 0;
    return 1;
}

int main()
{
    unsigned char a[16] = {};
    return check(a);
}
