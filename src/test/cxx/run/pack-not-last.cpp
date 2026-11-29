// [temp.deduct.type]/5.7, [temp.arg.explicit]/4: a function parameter pack
// before the last parameter deduces nothing and is empty (partition_alloc's
// FreelistEntry)
extern "C" int printf(const char *, ...);
struct entry {
    int v;
    template <typename... Args> entry(void *, Args &&..., bool b) : v(b + 10) {}
    entry(decltype(nullptr)) : v(1) {}
};
template <typename... Args> int count(Args..., int last)
{
    return last + static_cast<int>(sizeof...(Args));
}
int main()
{
    entry a(nullptr), b(static_cast<void *>(nullptr), true);
    int c = count(5);
    printf("%d %d %d\n", a.v, b.v, c);
    return a.v != 1 || b.v != 11 || c != 5;
}
