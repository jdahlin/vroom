/* [class.copy.assign]/2, [over.ics.rank]/3.3, /3.2.3: a class that declares
   a move assignment operator and a converting constructor, e = 3: the
   implicit copy assignment (deleted by the declared move) and the move
   assignment both convert 3 by the same constructor; the temporary is an
   rvalue, which X&& binds better, so the move assignment is called. */
enum Colour { red = 7, green = 9 };

struct Value {
    int v;
    int moves;
    Value() : v(0), moves(0) {}
    Value(int x) : v(x), moves(0) {}
    Value &operator=(Value &&o)
    {
        v = o.v;
        moves = moves + 1;
        return *this;
    }
};

template <class T> struct Holder {
    T value;
    int moves;
    Holder() : value(), moves(0) {}
    template <class U> Holder(U &&u) : value(static_cast<U &&>(u)), moves(0) {}
    Holder &operator=(Holder &&o)
    {
        value = o.value;
        moves = moves + 1;
        return *this;
    }
};

int main()
{
    Value a;
    a = 3;
    if (a.v != 3 || a.moves != 1)
        return 1;
    a = green;
    if (a.v != 9 || a.moves != 2)
        return 2;
    Holder<long> h;
    int x = 5;
    h = x;
    if (h.value != 5 || h.moves != 1)
        return 3;
    h = 6;
    if (h.value != 6 || h.moves != 2)
        return 4;
    return 0;
}
