// [class.compare.default]/4: a defaulted friend operator<=> declares an ==
// operator function too, also found by the member bodies analysed in the
// complete-class context before the friend's (libc++'s
// text_encoding::aliases_view::__iterator).
namespace std
{
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator!=(strong_ordering a, int)
    {
        return a.v != 0;
    }
};
inline constexpr strong_ordering strong_ordering::less{-1},
    strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
} // namespace std

struct View {
    struct Iterator {
        friend constexpr auto operator<=>(const Iterator &,
                                          const Iterator &) noexcept = default;
        unsigned short at;
    };
    Iterator begin() const { return Iterator{1}; }
    int self() const { return begin() != begin(); }
};

int main()
{
    View view;
    View::Iterator a{1}, b{4};
    int steps = 0;
    for (; a != b; ++a.at)
        steps++;
    return (steps - 3) + view.self() + !(a == b);
}
