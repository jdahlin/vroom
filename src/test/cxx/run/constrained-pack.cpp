// [temp.param]/4: a type-constraint on a template parameter pack is the fold
// (C<T> && ...): every element must satisfy it.
template <class T> concept Small = sizeof(T) <= 4;

template <Small... Ts> struct S { static constexpr int n = sizeof...(Ts); };

template <class... Ts> concept AllWork = requires { typename S<Ts...>; };

static_assert(AllWork<char, int>);
static_assert(AllWork<>);
static_assert(!AllWork<char, double>);
static_assert(!AllWork<double, char, int>);

int main()
{
    S<char, int> a;
    S<> b;
    if (a.n != 2 || b.n != 0)
        return 1;
    return 0;
}
