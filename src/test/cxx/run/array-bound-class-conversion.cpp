// [expr.const]/8: an array bound of class type is contextually converted.
struct W {
    constexpr operator int() const { return 3; }
};

int main()
{
    int a[W{}];
    static_assert(sizeof(a) == 3 * sizeof(int));
    if (sizeof(a) != 3 * sizeof(int))
        return 1;
    return 0;
}
