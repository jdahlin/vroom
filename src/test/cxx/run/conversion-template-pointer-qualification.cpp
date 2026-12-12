/* [temp.deduct.conv]/6: a conversion function template to T** used
   for a more cv-qualified pointer type deduces T from the innermost
   level (const int) and converts by a qualification conversion. */
static int value = 7;
static int *slot = &value;
static int deduced_const = 0;
template <class T> struct is_const { enum { yes = 0 }; };
template <class T> struct is_const<const T> { enum { yes = 1 }; };
struct Holder {
    template <class T> operator T **()
    {
        deduced_const = is_const<T>::yes;
        return const_cast<T **>(&slot);
    }
};
int main()
{
    Holder h;
    const int *const *p = h;
    if (**p != 7 || deduced_const != 1)
        return 1;
    int **q = h;
    if (**q != 7 || deduced_const != 0)
        return 2;
    return 0;
}
