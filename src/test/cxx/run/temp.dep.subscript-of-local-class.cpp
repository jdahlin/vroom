// cxx-run-flags: -std=c++23
// [temp.dep]/1: x[y] with a class of the current instantiation that has a
// conversion function: the operator[] is chosen, and its return type made, in
// the instantiation (Boost.Spirit's no_case[symbols])
extern "C" int printf(const char *, ...);

template <class A> struct child {
    typedef A &type;
};
template <class T> struct expression {
    int n;
    template <class A> expression<typename child<A>::type> operator[](A &a) const
    {
        return {n + a.own()};
    }
};
expression<int> const outer = {10};
struct Index {
    int at;
    operator int() const { return at; }
};

template <class I> int local()
{
    struct Tags : Index {
        int own() { return static_cast<int>(sizeof(I)); }
    } tags;
    tags.at = 2;
    int array[3] = {5, 6, 7};
    return outer[tags].n * 100 + array[tags] * 10 + tags[array];
}
template <class I> struct Grammar {
    struct Tags : Index {
        int own() { return static_cast<int>(sizeof(I)) + 1; }
        int operator[](const Tags &other) const { return other.at; }
    } tags;
    int got;
    Grammar()
    {
        tags.at = 1;
        got = outer[tags].n * 10 + tags[tags];
    }
};

int main()
{
    printf("%d %d\n", local<char>(), Grammar<short>().got);
}
