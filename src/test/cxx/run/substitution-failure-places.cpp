/* [temp.deduct]/8, where a substitution fails: a private constructor asked for
   in a base class's template argument (GCC's concepts-requires31.C), a noexcept
   condition that is no constant (noexcept-type26.C) */
// std: c++20
template <bool B> struct Constant {
    static constexpr bool value = B;
};
template <typename T> struct DefaultConstructible : Constant<requires { T(); }> {
};
class Private {
    Private();
};
struct Public {
};
static_assert(!DefaultConstructible<Private>::value);
static_assert(DefaultConstructible<Public>::value);

template <class T> int f(void (*)() noexcept(T::value)) = delete;
template <class T> int f(...)
{
    return 7;
}
struct NotConstant {
    static bool value;
};

int main()
{
    return f<NotConstant>(nullptr) == 7 ? 0 : 1;
}
