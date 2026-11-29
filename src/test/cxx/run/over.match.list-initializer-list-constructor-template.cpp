/* [over.match.list]/1.1: a constructor template whose parameter is a
   std::initializer_list is an initializer-list constructor (abseil's
   Span, in StrFormat); [temp.deduct.call]/1: other constructor templates
   take braced arguments */
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    __SIZE_TYPE__ count;

  public:
    const E *begin() const noexcept { return first; }
    const E *end() const noexcept { return first + count; }
};
} // namespace std

extern "C" int printf(const char *, ...);

struct Arg {
    template <class T> explicit Arg(const T &v) : value(static_cast<int>(v)) {}
    int value;
};

template <class T> struct Span {
    using value_type = __remove_const(T);
    template <class L = T, class = decltype(sizeof(L))>
    Span(std::initializer_list<value_type> v) : total(0)
    {
        for (const value_type &each : v)
            total = total * 100 + each.value;
    }
    int total;
};

struct Pair {
    int a, b;
};

struct Takes {
    template <class T> Takes(Pair p, T x) : v(p.a * 10 + p.b + x) {}
    int v;
};

static int sum(Span<const Arg> s) { return s.total; }

int main()
{
    int x = 3;
    printf("%d %d\n", sum({Arg(x)}), sum({Arg(1), Arg(2L)}));
    Takes t({1, 2}, 100);
    printf("%d\n", t.v);
    return 0;
}
