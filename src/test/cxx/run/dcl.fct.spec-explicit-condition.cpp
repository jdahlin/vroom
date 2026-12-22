// [dcl.fct.spec]/4: explicit ( constant-expression ): a constructor is a
// converting one when it is false, of a class, a class template (its
// arguments) and a constructor template (its own).
struct Plain {
    int which;
    explicit(false) Plain(int) : which(1) {}
    explicit(sizeof(int) == 4) Plain(long) : which(2) {}
};
template <class T> struct Wrap {
    int which;
    explicit(sizeof(T) > 4) Wrap(T) : which(sizeof(T)) {}
    Wrap(const Wrap &) = default;
};
struct Any {
    int which;
    template <class T> explicit(sizeof(T) == 1) Any(T) : which(sizeof(T)) {}
};
static int plain(Plain p) { return p.which; }
template <class To, class From>
concept converts = requires(void f(To), From from) { f(from); };
static_assert(converts<Wrap<int>, int>);
static_assert(!converts<Wrap<long long>, long long>);
static_assert(converts<Any, int> && !converts<Any, char>);

int main()
{
    Plain direct(2L);
    Wrap<long> wide(3L);
    Any one('a');
    if (plain(1) != 1 || direct.which != 2)
        return 1;
    if (wide.which != sizeof(long) || one.which != 1)
        return 2;
    return 0;
}
