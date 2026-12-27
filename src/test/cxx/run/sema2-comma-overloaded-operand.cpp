/* [over.over]/1: a comma's operand is no target that chooses among overloaded
   functions, so &T::f of several is no valid expression.  Boost.Histogram's
   is_axis */
struct Axis {
    int index(int) { return 0; }
    int size() { return 1; }
};
struct Overloaded {
    int index(int) { return 0; }
    int index(long) { return 0; }
    int size() { return 1; }
};
struct Variant {
    template <class U> int index(U) { return 0; }
    int size() { return 1; }
};

template <class T> int is_axis(T &t, decltype((t.size(), &T::index), 0))
{
    return 1;
}
template <class T> int is_axis(T &, float) { return 0; }

int main()
{
    Axis axis;
    Overloaded overloaded;
    Variant variant;
    if (is_axis(axis, 0) != 1)
        return 1;
    if (is_axis(overloaded, 0) != 0)
        return 2;
    return is_axis(variant, 0);
}
