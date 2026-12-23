/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_nullability]: among the specifiers a nullability asks for a
   pointer, a member pointer or a class marked _Nullable (some of std's need
   no mark); of a dependent type a substitution failure ([temp.deduct]/8) */
namespace std
{
template <class T> struct unique_ptr {
};
template <class T> struct weak_ptr {
};
} // namespace std
struct _Nullable Marked {
};
template <class T> struct _Nullable MarkedTemplate {
};
struct Derived : Marked {
};
struct Plain {
};
struct _Nullable Later;
struct Later {
};
enum Enumeration {};

template <class T, class = void> struct Takes {
    static constexpr bool value = false;
};
template <class...> using Void = void;
template <class T> struct Takes<T, Void<T _Nullable>> {
    static constexpr bool value = true;
};
static_assert(Takes<int *>::value);
static_assert(Takes<void (*)()>::value);
static_assert(Takes<int Plain::*>::value);
static_assert(Takes<Marked>::value);
static_assert(Takes<MarkedTemplate<int>>::value);
static_assert(Takes<Later>::value);
static_assert(Takes<std::unique_ptr<int>>::value);
static_assert(!Takes<std::weak_ptr<int>>::value);
static_assert(!Takes<int>::value);
static_assert(!Takes<int *&>::value);
static_assert(!Takes<decltype(nullptr)>::value);
static_assert(!Takes<Derived>::value);
static_assert(!Takes<Plain>::value);
static_assert(!Takes<Enumeration>::value);

typedef int *Pointer;
template <class T> using NonNull = T _Nonnull;
template <class T> struct Holder {
    T _Nullable held;
};
template <class T> int chosen(T _Nonnull)
{
    return 1;
}
int chosen(...)
{
    return 2;
}
int read(Pointer _Nonnull from)
{
    return *from;
}

int main()
{
    int three = 3;
    NonNull<int *> p = &three;
    Holder<int *> holder{p};
    std::unique_ptr<int> _Nonnull smart;
    (void)smart;
    if (chosen(p) != 1 || chosen(3) != 2)
        return 1;
    return read(holder.held) - 3;
}
