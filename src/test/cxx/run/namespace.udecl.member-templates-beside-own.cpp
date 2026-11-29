// [namespace.udecl]/14: a using-declaration of a base's member function
// templates after the class's own function of the name: both are
// candidates, the own one preferred where both match exactly
// ([over.match.best]) (abseil's MixingHashState::combine_contiguous)
template <class H> struct Base {
    template <class T> static H add(H state, const T *data, int size);
    static int one(int a)
    {
        return a;
    }
};

struct State : Base<State> {
    int s;
    static State add(State h, const unsigned char *first, int size)
    {
        h.s += size + first[0];
        return h;
    }
    using State::Base::add;
    static int one(int a, int b)
    {
        return a + b + 10;
    }
    using State::Base::one;

    static int inside()
    {
        State h{{}, 1};
        unsigned char c[1] = {2};
        char d[1] = {7};
        return add(h, c, 3).s * 100 + add(h, d, 1).s;
    }
};

template <class H>
template <class T>
H Base<H>::add(H state, const T *data, int size)
{
    state.s += 100 * size + data[0];
    return state;
}

int main()
{
    State h{{}, 1};
    unsigned char c[1] = {2};
    char d[1] = {7};
    if (State::add(h, c, 3).s != 6)
        return 1;
    if (State::add(h, d, 1).s != 108)
        return 2;
    if (State::inside() != 708)
        return 3;
    if (State::one(1) != 1 || State::one(1, 2) != 13)
        return 4;
    return 0;
}
