/* [temp.deduct.partial]: T * is more specialized than
   typename identity<T>::type *, whose pointee is a non-deduced context
   (abseil's Condition(bool (*)(T *), T *)). */
template <class T> struct identity {
    using type = T;
};
template <class T> int f(T *, T *) { return 2; }
template <class T> int f(T *, typename identity<T>::type *) { return 3; }
struct condition {
    int k;
    template <class T> condition(bool (*)(T *), T *) : k(20) {}
    template <class T, class = void>
    condition(bool (*)(T *), typename identity<T>::type *) : k(30)
    {
    }
};
static bool is_zero(int *) { return true; }
static bool is_const(const int *) { return true; }
int main()
{
    int x = 0;
    condition c(is_zero, &x), d(is_const, &x);
    return f(&x, &x) + c.k + d.k - 52;
}
