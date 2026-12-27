/* [namespace.udecl], [over.match.funcs]/5: a base's trivial copy assignment
   named by a using-declaration assigns the base class subobject only
   (Boost.Beast's filtering_cancellation_slot) */
struct First {
    int first = 7;
};
struct Second {
    int second = 1;
};
struct Both : First, Second {
    int own = 5;
    using Second::operator=;
};
template <class Base> struct Wrapper : Base {
    int own = 5;
    using Base::operator=;
};
struct Longer : Second {
    int more = 9;
};

static Second made(int value)
{
    Second object;
    object.second = value;
    return object;
}

static constexpr int constant()
{
    Both both;
    Second value{3};
    both = value;
    return both.first * 100 + both.second * 10 + both.own;
}
static_assert(constant() == 735);

int main()
{
    Both both;
    Second value = made(3);
    Second &result = both = value;
    if (both.first != 7 || both.second != 3 || both.own != 5)
        return 1;
    if (&result != &static_cast<Second &>(both))
        return 2;
    Wrapper<Second> wrapper;
    wrapper = made(4);
    if (wrapper.second != 4 || wrapper.own != 5)
        return 3;
    Longer longer;
    longer.second = 6;
    wrapper = longer;
    return wrapper.second != 6 || wrapper.own != 5;
}
