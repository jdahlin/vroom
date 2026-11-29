// [temp.deduct.call]/1, [temp.deduct.type]/5.7: a function parameter pack
// before the last parameter is never deduced: empty without written arguments.
struct entry {
    int kind;
    template <class... Args> entry(entry *next, Args &&...) : kind(1) {}
    template <class... Args>
    entry(void *next, Args &&..., bool shadow) : kind(2 + shadow)
    {
    }
};
template <class... A, class T> int count(A..., T t)
{
    return int(sizeof...(A)) * 100 + int(t);
}
int main()
{
    entry a(nullptr);
    entry b(static_cast<void *>(nullptr), true);
    if (a.kind != 1)
        return 1;
    if (b.kind != 3)
        return 2;
    return count(7) - 7;
}
