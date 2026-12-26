/* cxx-run-flags: -std=c++20 */
/* [dcl.init.list]/3.5: a class with a default constructor is value-initialized from {}, also when that constructor is
   a specialization of a template */
namespace std
{
template <class T> class initializer_list
{
    const T *first;
    __SIZE_TYPE__ count;

  public:
    constexpr __SIZE_TYPE__ size() const { return count; }
};
} // namespace std
struct Pack {
    int kind;
    template <class... T> Pack(T...) : kind(1) {}
    Pack(std::initializer_list<int>) : kind(9) {}
};
struct Defaulted {
    int kind;
    template <class T = int> Defaulted() : kind(2 + sizeof(T)) {}
    Defaulted(std::initializer_list<int>) : kind(9) {}
};
/* its constructor takes no list of none: it is no default constructor */
struct Constrained {
    int kind;
    template <class T = int>
        requires(sizeof(T) == 1)
    Constrained() : kind(1)
    {
    }
    Constrained(std::initializer_list<int> list) : kind(3 + static_cast<int>(list.size())) {}
};
int of(Pack p)
{
    return p.kind;
}
struct Holder {
    Pack pack;
    Defaulted defaulted;
};
int main()
{
    Pack pack{};
    Pack copied = {};
    if (pack.kind != 1 || copied.kind != 1 || Pack{}.kind != 1 || of({}) != 1 || Pack{1}.kind != 9)
        return 1;
    Defaulted defaulted{};
    if (defaulted.kind != 6)
        return 2;
    Constrained constrained{};
    if (constrained.kind != 3)
        return 3;
    Holder holder{{}, {}};
    if (holder.pack.kind != 1 || holder.defaulted.kind != 6)
        return 4;
    return 0;
}
