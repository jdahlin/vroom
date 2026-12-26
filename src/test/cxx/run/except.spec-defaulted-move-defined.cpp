/* [except.spec]/13: a member of a class template defaulted with a
   noexcept-specifier needs its value where it is defined */
//% flags -std=c++17 -fexceptions
int moved;
struct Part {
    Part() {}
    Part(const Part &) {}
    Part(Part &&) noexcept { moved++; }
    Part &operator=(Part &&) noexcept
    {
        moved += 10;
        return *this;
    }
};
template <class T> struct Whole {
    T number;
    Part part;
    Whole() = default;
    Whole(Whole &&) noexcept(sizeof(T) > 1) = default;
    Whole &operator=(Whole &&) noexcept(sizeof(T) > 1) = default;
};
struct Outer {
    Whole<int> whole;
};
int main()
{
    Whole<int> first{};
    first.number = 3;
    Whole<int> second(static_cast<Whole<int> &&>(first));
    Outer outer{static_cast<Whole<int> &&>(second)};
    first = static_cast<Whole<int> &&>(outer.whole);
    return moved != 12 || first.number != 3;
}
