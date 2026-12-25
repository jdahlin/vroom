/* diag-vxx-flags: -std=c++20 */
/* [class.base.init]/11, [class.default.ctor]/4: a reference member's default
   member initializer that binds a temporary is an error where the defaulted
   constructor that uses it is defined, which only an odr-use does */
struct Text {
    int length;
    Text(int n = 0) : length(n) {}
};
template <class T> struct Used {
    T data{};
};
Used<const Text &> *used()
{
    return new Used<const Text &>();
}
struct Unused {
    Unused() = default;
    const Text &data{};
};
bool unused = noexcept(Unused());
struct Base {
    Base() = default;
    const Text &data{};
};
struct Derived : Base {
};
Derived *derived()
{
    return new Derived;
}
