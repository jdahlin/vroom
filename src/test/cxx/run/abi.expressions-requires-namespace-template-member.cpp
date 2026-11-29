// [abi:expressions]: ns::Q<T>::value in a trailing requires-clause is an
// <unresolved-name> with the namespaces and Q<T> as qualifier levels
extern "C" int printf(const char *, ...);

namespace outer
{
namespace base
{
template <class T> struct is_copyable {
    static constexpr bool value = __is_trivially_copyable(T);
};
}
template <typename T> T *NewArray(unsigned long)
{
    static T a[16];
    return a;
}
template <typename T>
T *NewArray(unsigned long size, T def)
    requires base::is_copyable<T>::value
{
    T *r = NewArray<T>(size);
    for (unsigned long i = 0; i < size; ++i)
        r[i] = def;
    return r;
}
}

int main()
{
    int *p = outer::NewArray<int>(4, 3);
    printf("%d %d\n", p[0], p[3]);
}
