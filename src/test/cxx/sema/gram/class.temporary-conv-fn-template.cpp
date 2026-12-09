// [class.temporary]/4: aggregate prvalue at namespace scope converted via a
// conversion function of a class template specialization.
template <typename T> struct Box {
    T v;
    constexpr operator T() const { return v; }
};
int a = Box<int>{42};
constexpr int b = Box<int>{7};
static_assert(b == 7);
