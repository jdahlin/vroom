/* cxx-run-flags: -std=c++20 */
/* [dcl.struct.bind]/4: a tuple-like binding of class type in a constant expression is bound to its element; it is no
   variable that is default-initialized */
namespace std
{
template <class T> struct tuple_size;
template <class T> struct tuple_size<const T> : tuple_size<T> {
};
template <unsigned long I, class T> struct tuple_element;
template <unsigned long I, class T> struct tuple_element<I, const T> {
    using type = const typename tuple_element<I, T>::type;
};
}
struct Text {
    const char *at;
    constexpr Text() : at(nullptr) {}
    constexpr Text(const char *s) : at(s) {}
};
struct Entry {
    int key;
    Text text;
};
template <> struct std::tuple_size<Entry> {
    static constexpr int value = 2;
};
template <> struct std::tuple_element<0, Entry> {
    using type = int;
};
template <> struct std::tuple_element<1, Entry> {
    using type = Text;
};
template <unsigned long I> constexpr const auto &get(const Entry &e)
{
    if constexpr (I == 0)
        return e.key;
    else
        return e.text;
}
constexpr Entry entries[] = {{3, "c"}, {4, "d"}};
constexpr int copied()
{
    int sum = 0;
    for (const auto &[key, text] : entries) {
        Text own = text;
        sum += key * own.at[0];
    }
    const auto [key, text] = entries[1];
    return sum + key + text.at[0];
}
static_assert(copied() == 3 * 'c' + 4 * 'd' + 4 + 'd');
struct Plain {
    Text text;
    int n;
};
constexpr int assigned()
{
    Plain p{"c", 1};
    auto &[text, n] = p;
    text = Text("d");
    n = 5;
    Text pair[2] = {"a", "b"};
    auto &[first, second] = pair;
    second = Text("x");
    auto [one, two] = pair;
    one = Text("y");
    return p.text.at[0] + p.n + pair[0].at[0] + pair[1].at[0];
}
static_assert(assigned() == 'd' + 5 + 'a' + 'x');
int main()
{
    return copied() != 3 * 'c' + 4 * 'd' + 4 + 'd' || assigned() != 'd' + 5 + 'a' + 'x';
}
