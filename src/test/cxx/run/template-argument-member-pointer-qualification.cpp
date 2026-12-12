// [temp.arg.nontype] (C++03 /5): a pointer to data member argument takes
// a qualification conversion: &Y::y of type int Y::* for a const int Y::*
// parameter.
struct X {
    int x;
};
struct Y : X {
    int y;
};
template <const int Y::*P> struct X1 {
    static int get(const Y &o) { return o.*P; }
};

int main()
{
    Y o;
    o.x = 1;
    o.y = 3;
    if (X1<&Y::y>::get(o) != 3)
        return 1;
    o.y = 4;
    return X1<&Y::y>::get(o) != 4;
}
