// A call that needs no cleanup of its own, in a function that has an exception table for a later one, lets
// an exception through ([except.ctor]/1): arm64 left it out of the table, where C++'s personality routine
// calls std::terminate (Itanium C++ ABI, level III).
static int destroyed;
struct H {
    H(int n)
    {
        if (n)
            throw 1;
    }
    ~H() { destroyed++; }
};
static void first(int n) { H a(n); }
static void second(int n)
{
    H a(0);
    H b(n);
}
int main()
{
    try {
        first(1);
        return 1;
    } catch (int) {
    }
    try {
        second(1);
        return 2;
    } catch (int) {
    }
    return destroyed != 1;
}
