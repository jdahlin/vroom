/* A class whose base names __is_nothrow_convertible ([ext.clang]), first
   named in an alias template's body: the alias and a later use see the
   class's value. */
template <class T, T v>
struct integral {
    static const T value = v;
};
template <class T, class U>
struct convertible : integral<bool, __is_nothrow_convertible(T, U)> {};

template <bool B, class T = void>
struct enable {};
template <class T>
struct enable<true, T> {
    typedef T type;
};
template <class T, class... Ts>
using pick = typename enable<convertible<int, long>::value, T>::type;

pick<int, char> x = 7;
int y = convertible<int, long>::value;
struct Q {};
int n = convertible<int, Q>::value;
int main()
{
    if (x != 7 || sizeof(x) != sizeof(int))
        return 1;
    if (y != 1 || n != 0)
        return 2;
    return 0;
}
