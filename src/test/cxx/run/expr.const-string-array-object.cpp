// [dcl.init.string]/1, /3, [expr.const]: the object of a constexpr character
// array initialized by a string-literal, where a constant expression takes
// its address or reads through a pointer to it (abseil's android_log_tag).
constexpr char tag[] = "native";
constexpr char padded[10] = "ab";
constexpr const char *first = tag;
constinit const char *second = tag;
static_assert(*first == 'n' && first[5] == 'e' && first[6] == 0);

constexpr int sum(const char *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}
static_assert(sum(padded, 10) == 'a' + 'b');

struct holder {
    _Atomic(const char *) name;
    constexpr explicit holder(const char *n) : name(n) {}
};
constinit holder held{tag};

int main()
{
    if (first != tag || second != tag)
        return 1;
    if (__c11_atomic_load(&held.name, __ATOMIC_RELAXED) != tag)
        return 2;
    return 0;
}
