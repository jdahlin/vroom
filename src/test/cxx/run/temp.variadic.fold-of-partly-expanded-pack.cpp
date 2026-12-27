// cxx-run-flags: -std=c++23
// [temp.variadic]/9: a fold over an alias template's pack whose arguments are
// types and another template's expansion: ((E op A) op ... op Ts) op B
// (LibreOffice's comphelper::detail::FilterNewInterfaces)
extern "C" int printf(const char *, ...);

template <typename... Ts> struct List {
    static constexpr int size = sizeof...(Ts);
};
template <typename... As, typename... Bs>
List<As..., Bs...> operator+(List<As...>, List<Bs...>);
template <typename T, typename U> struct is_same {
    static constexpr bool value = false;
};
template <typename T> struct is_same<T, T> {
    static constexpr bool value = true;
};
template <bool, typename T> struct Maybe {
    using type = List<T>;
};
template <typename T> struct Maybe<false, T> {
    using type = List<>;
};

template <typename Base, typename... Is>
using Left = decltype((List<Base>{} + ... +
                       typename Maybe<!is_same<Is, Base>::value, Is>::type{}));
template <typename Base, typename... Is>
using Right = decltype((typename Maybe<!is_same<Is, Base>::value, Is>::type{} +
                        ... + List<Base>{}));

template <typename Base, typename... Extra>
using LeftOf = Left<Base, char, long, Extra...>;
template <typename Base, typename... Extra>
using LeftAround = Left<Base, char, Extra..., long>;
template <typename Base, typename... Extra>
using RightAround = Right<Base, char, Extra..., long>;

static_assert(is_same<LeftOf<int, short, int>, List<int, char, long, short>>::value);
static_assert(is_same<LeftOf<int>, List<int, char, long>>::value);
static_assert(is_same<LeftAround<int, short, bool>,
                      List<int, char, short, bool, long>>::value);
static_assert(is_same<LeftAround<char>, List<char, long>>::value);
static_assert(is_same<RightAround<int, short, bool>,
                      List<char, short, bool, long, int>>::value);
static_assert(is_same<RightAround<int>, List<char, long, int>>::value);

template <int... Ns> constexpr int minus = (100 - ... - Ns);
template <int... Ns> constexpr int unary = (... - Ns);
template <int... Ns> constexpr int unary_right = (Ns - ...);
template <int... Ns> int around() { return minus<1, Ns..., 2>; }
template <int... Ns> int unary_around() { return unary<50, Ns..., 2>; }
template <int... Ns> int right_around() { return unary_right<50, Ns..., 2>; }

int main()
{
    printf("%d %d\n", around<3, 4>(), around<>());
    printf("%d %d\n", unary_around<3, 4>(), unary_around<>());
    printf("%d %d\n", right_around<3, 4>(), right_around<>());
}
