// eh-vflags: -fvir-cxx=only
// the members and bases built are destroyed when a constructor throws
// ([except.ctor]/3), through landing pads built directly
int order[8], n;
struct Mark {
    int id;
    Mark(int i) : id(i)
    {
    }
    ~Mark()
    {
        order[n++] = id;
    }
};
[[gnu::noinline]] void thrower(int x)
{
    if (x)
        throw x;
}
struct Whole : Mark {
    Mark second, third;
    Whole(int x) : Mark(1), second(2), third(3)
    {
        thrower(x);
    }
};
int main()
{
    try {
        Whole w(5);
        return 1;
    } catch (int v) {
        if (v != 5 || n != 3 || order[0] != 3 || order[1] != 2 || order[2] != 1)
            return 2;
    }
    return 0;
}
