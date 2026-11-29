/* [temp.over]/1: a constructor template whose pointer-to-member parameter
   gets an argument that is none is no candidate (abseil's
   Condition(IsZero, &count)). */
struct condition {
    int k;
    condition(bool (*)(void *), void *) : k(1) {}
    template <typename T> condition(bool (*)(T *), T *) : k(2) {}
    template <typename T> condition(T *, bool (T::*)()) : k(4) {}
    template <typename T> condition(T *, bool (T::*)() const) : k(5) {}
};
static bool is_zero(void *) { return true; }
static bool of_int(int *) { return true; }
int main()
{
    int x = 0;
    condition c(is_zero, &x), d(of_int, &x);
    return c.k * 10 + d.k - 12;
}
