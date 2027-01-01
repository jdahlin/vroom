// [dcl.ambig.res]/1: in a declarator's parentheses, A::type &x with A an
// alias of a decltype is a parameter when another parameter before it could
// be no expression, or when x is declared nowhere (Boost.Spirit X3's
// BOOST_SPIRIT_DECLARE); a value's name before the & is an initializer's operand.

template <class T> struct Id {
};
template <class T, class U> struct Rule {
    using id = T;
    using type = U;
};
Rule<struct tag, int> const rule{};
struct Known {
    static constexpr int value = 6;
};
using Alias = decltype(rule);
typedef decltype(rule) Typedef;

template <class It>
bool parse(::Id<Alias::id>, It &first, It const &last, Alias::type &attr);
template <class It> int alone(Alias::type &attr);
template <class It> int pointer(It, Typedef::type *);
template <class It> int reference(It first, Alias::type &&, Alias::type);
int plain(int &first, Alias::type &attr);
int plain_alone(Typedef::type *attr);

template <class It>
bool parse(::Id<Alias::id>, It &first, It const &last, Alias::type &attr)
{
    attr = last - first;
    return true;
}
template bool parse<char>(::Id<Alias::id>, char &, char const &,
                          Alias::type &);
template <class It> int alone(Alias::type &attr)
{
    return attr + sizeof(It);
}
template <class It> int pointer(It, Typedef::type *at)
{
    return *at;
}
template <class It> int reference(It first, Alias::type &&a, Alias::type b)
{
    return first + a + b;
}
int plain(int &first, Alias::type &attr)
{
    return first - attr;
}
int plain_alone(Typedef::type *attr)
{
    return *attr;
}

int mask = 3;
int masked(Known::value & mask);
int multiplied(Known::value * mask);
struct Pair {
    int a, b;
    Pair(int a, int b) : a(a), b(b) {}
};
Pair pair(int(mask), Known::value & mask);

int main()
{
    char first = 2, last = 7;
    int attr = 0;
    if (!parse(Id<tag>(), first, last, attr) || attr != 5)
        return 1;
    if (alone<char>(attr) != 6 || pointer(1, &attr) != 5)
        return 2;
    if (reference(1, 2, 3) != 6 || plain(attr, attr) != 0 ||
        plain_alone(&attr) != 5)
        return 3;
    if (masked != 2 || multiplied != 18 || pair.a != 3 || pair.b != 2)
        return 4;
    int local(Known::value & attr);
    return local == 4 ? 0 : 5;
}
