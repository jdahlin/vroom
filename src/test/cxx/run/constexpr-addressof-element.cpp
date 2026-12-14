// std::addressof of an array element, in a constant evaluation, is a pointer
// into that array ([expr.add]/4): libc++'s short string takes it so
// (pointer_to(__rep_.__s.__data_[0])) and moves it by the capacity.
namespace std {
template <class T> constexpr T *addressof(T &r) noexcept
{
    return __builtin_addressof(r);
}
} // namespace std

struct Short {
    char data[23];
};
struct Rep {
    Short s;
};

constexpr bool last_is_zero()
{
    Rep r{};
    char *p = std::addressof(r.s.data[0]);
    return *(p + 22) == 0 && (p + 23) - p == 23;
}
static_assert(last_is_zero());

int main()
{
    return 0;
}
