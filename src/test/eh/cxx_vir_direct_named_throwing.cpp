// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _Z4makei
// a named return object with a destructor that may throw is destroyed when a
// later call throws ([except.ctor]/1)
int destroyed;
struct Guard {
    int v = 0;
    ~Guard() noexcept(false)
    {
        destroyed++;
    }
};
[[gnu::noinline]] void fail(int v)
{
    if (v)
        throw v;
}
[[gnu::noinline]] Guard make(int v)
{
    Guard g;
    fail(v);
    return g;
}
int main()
{
    try {
        make(5);
        return 1;
    } catch (int v) {
        if (v != 5 || destroyed != 1)
            return 2;
    }
    return 0;
}
