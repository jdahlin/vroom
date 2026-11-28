// std: c++20
/* [basic.compound]/3.3 and [expr.add]/4: the address of an object a
   reference designates, an element of an array, is a pointer into that
   array, which pointer arithmetic may move (libc++'s
   pointer_traits<T *>::pointer_to(__data_[0]) of a string's buffer) */
constexpr char *address(char &c)
{
    return &c;
}
constexpr bool through_a_parameter()
{
    char a[23] = {};
    char *p = address(a[0]);
    p += 23;
    return p - a == 23;
}
static_assert(through_a_parameter());
constexpr bool through_a_local_reference()
{
    int a[4] = {1, 2, 3, 4};
    int &r = a[1];
    int *p = &r;
    return p[1] == 3 && *(p + 2) == 4 && p - a == 1;
}
static_assert(through_a_local_reference());
struct Holder {
    char data[8];
    constexpr char *first()
    {
        return address(data[0]);
    }
};
constexpr bool through_a_member()
{
    Holder h = {};
    char *p = h.first();
    p[7] = 'x';
    return h.data[7] == 'x' && p + 8 == h.data + 8;
}
static_assert(through_a_member());
int main()
{
    return 0;
}
