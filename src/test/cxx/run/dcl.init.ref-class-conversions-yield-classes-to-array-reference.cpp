// [dcl.init.ref]/5, [over.best.ics]/4, [temp.deduct.conv]: a class whose
// only conversion function is a template yielding a class
// (operator box<T>()) does not convert to a reference to an array: that
// would take a second user-defined conversion, so __is_convertible is
// false and the other overload is chosen (gmock's ElementsAreMatcher
// against const T (&)[N]).

template <class T> struct box {
    T v;
};
struct matcher {
    int k;
    template <class T> operator box<T>() const { return box<T>{T()}; }
};

template <bool B> struct pick {
    static int run() { return 1; }
};
template <> struct pick<false> {
    static int run() { return 2; }
};

static_assert(!__is_convertible(matcher, const char (&)[2]), "array ref");
static_assert(!__is_convertible(matcher, const int &), "scalar ref");
static_assert(__is_convertible(matcher, box<int>), "class");

int main()
{
    if (pick<__is_convertible(matcher, const char (&)[2])>::run() != 2)
        return 1;
    box<int> b = matcher{3};
    if (b.v != 0)
        return 2;
    return 0;
}
