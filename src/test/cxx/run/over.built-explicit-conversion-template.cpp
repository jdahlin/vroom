/* [over.built], [class.conv.fct]/2: a built-in operator on a class converts
   by its implicit operator T*(); its explicit conversion function template
   takes no part (Skia's raw_ptr) */
template <typename T> struct raw_ptr {
    T *p;
    constexpr operator T *() const { return p; }
    template <typename U> constexpr explicit operator U *() const { return nullptr; }
};
int main()
{
    int a[4] = {1, 2, 3, 4};
    raw_ptr<const int> r{a};
    const int *q = r + 2u;
    if (*q != 3 || *(r + 1) != 2 || r - a != 0 || !(r == a) || r[3] != 4)
        return 1;
    if (!(r < a + 1))
        return 2;
    return 0;
}
