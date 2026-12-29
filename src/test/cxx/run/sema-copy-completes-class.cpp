// [temp.inst]/2: an object copied or moved from a glvalue of a specialization
// nothing completed before is made by the class's constructor, not bytewise.
// The factories are defined last, so that nothing else completes the classes.
template <class T> T &&moved(T &t)
{
    return static_cast<T &&>(t);
}
struct Self {
    Self *self;
    Self() : self(this)
    {
    }
    Self(const Self &) : self(this)
    {
    }
    Self(Self &&) : self(this)
    {
    }
    ~Self()
    {
        self = nullptr;
    }
};
template <int, class T> struct Holder {
    T first;
    long second = 7;
};
template <int I> Holder<I, Self> &made();

int bound_by_move()
{
    auto [first, second] = moved(made<1>());
    return first.self == &first && second == 7;
}
int bound_by_copy()
{
    auto [first, second] = made<2>();
    return first.self == &first && second == 7;
}
int bound_directly()
{
    auto [first, second](made<3>());
    return first.self == &first && second == 7;
}
int bound_in_list()
{
    auto [first, second]{made<4>()};
    return first.self == &first && second == 7;
}
int deduced()
{
    auto held = made<5>();
    return held.first.self == &held.first;
}
Holder<6, Self> returned()
{
    return made<6>();
}
int taken(Holder<7, Self> held)
{
    return held.first.self == &held.first;
}
int captured()
{
    auto &held = made<8>();
    return [held] { return held.first.self == &held.first; }();
}
int captured_by_move()
{
    return [held = moved(made<9>())] {
        return held.first.self == &held.first;
    }();
}
int in_array()
{
    Holder<10, Self> held[] = {made<10>()};
    return held[0].first.self == &held[0].first;
}

int main()
{
    if (!bound_by_move())
        return 1;
    if (!bound_by_copy())
        return 2;
    if (!bound_directly())
        return 3;
    if (!bound_in_list())
        return 4;
    if (!deduced())
        return 5;
    Holder<6, Self> held = returned();
    if (held.first.self != &held.first)
        return 6;
    if (!taken(made<7>()))
        return 7;
    if (!captured())
        return 8;
    if (!captured_by_move())
        return 9;
    if (!in_array())
        return 10;
    return 0;
}

template <int I> Holder<I, Self> &made()
{
    static Holder<I, Self> held;
    return held;
}
