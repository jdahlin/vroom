/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.ics.list], [temp.variadic]/5: a braced-init-list argument beside a
// pack expansion has no type: the parameter it initializes decides, in a
// call of a member template, a function template, a function and an object
template <class T> T &&forward(T &t) { return static_cast<T &&>(t); }
struct Options {
    int unit = 10;
};
struct Symbols {
    int allowed = 100;
};
struct State {
    int value;
};
struct Consumer {
    template <class... F>
    static int consume(State &s, Symbols a, Options o, F &&...f)
    {
        return ((s.value + a.allowed + o.unit) + ... + f);
    }
    template <class... F> static int consume(State &s, Symbols a, F &&...f)
    {
        return consume(s, a, {}, forward<F>(f)...);
    }
    template <class... F> static int consume(State &s, F &&...f)
    {
        return consume(s, {}, {}, forward<F>(f)...);
    }
};
namespace n
{
struct Tag {
    int value;
};
int associated(Tag t, Options o, int x) { return t.value + o.unit + x; }
}
int plain(Options o, int a, int b) { return o.unit + a * b; }
struct Callable {
    int operator()(Options o, int a, int b) const { return o.unit + a - b; }
};
template <class T, class... F> int calls(T t, F... f)
{
    return associated(t, {}, sizeof...(f)) + plain({}, f...) +
           Callable()({7}, f...) + associated(t, {1}, (f + ...)) * 0;
}
int main()
{
    State s{1};
    if (Consumer::consume(s, 2, 3) != 116)
        return 1;
    if (Consumer::consume(s) != 111)
        return 2;
    if (calls(n::Tag{5}, 6, 4) != 5 + 10 + 2 + 34 + 9)
        return 3;
    return 0;
}
