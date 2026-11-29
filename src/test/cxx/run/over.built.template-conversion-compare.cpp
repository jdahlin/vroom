// [over.built], [temp.deduct.conv]: a pointer compared with an object of a
// class whose conversion function is a template converts the object to the
// pointer's type (cppgc's SentinelPointer)
struct Sentinel {
    template <class T> operator T *() const
    {
        return reinterpret_cast<T *>(2);
    }
    friend bool operator==(Sentinel, Sentinel) { return true; }
    friend bool operator!=(Sentinel, Sentinel) { return false; }
};
constexpr Sentinel sentinel{};

struct Base {
    int x;
};

bool is_sentinel(const void *p)
{
    return !p || p == sentinel;
}

int main()
{
    int i = 0;
    const void *two = reinterpret_cast<const void *>(2);
    Base *b = reinterpret_cast<Base *>(2);
    int array[2] = {};
    if (is_sentinel(&i) || !is_sentinel(two) || !is_sentinel(nullptr))
        return 1;
    if (b != sentinel || !(sentinel == b))
        return 2;
    if (array == sentinel || !(sentinel != array))
        return 3;
    if (!(sentinel == sentinel))
        return 4;
    return 0;
}
