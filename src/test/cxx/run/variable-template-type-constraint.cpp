// [temp.param]/4, [temp.names]/8: type-constraints on a variable template's
// parameters.
template <class T> concept small_type = sizeof(T) <= 4;
template <class T, class U> inline constexpr bool same = false;
template <class T> inline constexpr bool same<T, T> = true;
template <small_type T, small_type... Hints>
inline constexpr bool has = (same<T, Hints> || ...);
template <small_type T> int size = sizeof(T);
int main()
{
    if (!has<int, char, int>)
        return 1;
    if (has<char, int>)
        return 2;
    return size<short> - 2;
}
