// std: c++20
/* [stmt.dcl]/2, [class.dtor]: a local's destructor runs on that local at the
   end of its block, also when its initialization made other objects the
   evaluation keeps (the temporaries of the constructor's arguments) */
struct Counter {
    int *log;
    int value;
    constexpr Counter(int *l, const int &v) : log(l), value(v) {}
    constexpr ~Counter()
    {
        *log += value;
    }
};
struct Wide {
    long a, b;
    constexpr Wide(long x, long y) : a(x), b(y) {}
};
constexpr int run()
{
    int total = 0;
    {
        Counter c(&total, 5);
        Counter e(&total, 1 + 2);
        Counter d(&total, 7);
        Wide w(1, 2);
        (void)w;
    }
    return total;
}
static_assert(run() == 15);
int main()
{
    return run() != 15;
}
