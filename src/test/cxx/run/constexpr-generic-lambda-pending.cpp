// a generic lambda's call operator, first used where a function template is
// instantiated (queued), then in a constant expression
template <class T>
constexpr bool has(const T *first, const T *last, const T &value)
{
    auto same = [&]<class V>(V &&v) -> bool { return v == value; };
    for (; first != last; ++first)
        if (same(*first))
            return true;
    return false;
}
struct Reg {
    int code;
    constexpr bool operator==(const Reg &o) const { return code == o.code; }
};
constexpr Reg regs[] = {{1}, {2}, {3}};
constexpr Reg nine = {9};
constexpr Reg two = {2};
static_assert(!has(regs, regs + 3, nine));
static_assert(has(regs, regs + 3, two));
int main()
{
    return has(regs, regs + 3, nine);
}
