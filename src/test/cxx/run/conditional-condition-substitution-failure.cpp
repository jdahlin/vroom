/* a substitution failure in a conditional's condition is one for the whole
   expression (harfbuzz's StructAfter) */
template <class T> struct is_const { static constexpr bool value = false; };
template <class T> struct is_const<const T> { static constexpr bool value = true; };
template <class T> auto pick(const T &) -> int { return 1; }
template <class T>
auto pick(T &) -> decltype(sizeof(int[is_const<T>::value ? -1 : +1]) > 0 ? 2 : 0) { return 2; }
int main()
{
    const int c = 0;
    int m = 0;
    return pick(c) * 10 + pick(m) != 12;
}
