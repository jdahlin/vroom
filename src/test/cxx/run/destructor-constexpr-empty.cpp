/* cxx-run-flags: -std=c++20 */
// A constexpr destructor with an empty body of a class with no base and no
// destroyed member is no code for clang: no function, no call, and a global's
// destructor is not registered.  One with a statement in it is code.
struct Empty {
    int x;
    constexpr Empty(int v) : x(v) {}
    constexpr ~Empty() {}
};

struct Counts {
    int x;
    constexpr Counts(int v) : x(v) {}
    constexpr ~Counts() { if (x == 4) count = 1; }
    static int count;
};
int Counts::count = 0;

Empty global_empty(1);
Counts global_counts(2);

int main()
{
    {
        Empty e(3);
        Counts c(4);
        if (e.x + c.x != 7)
            return 1;
    }
    return Counts::count == 1 ? 0 : 2;
}
