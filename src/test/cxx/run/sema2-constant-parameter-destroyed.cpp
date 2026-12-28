/* [class.dtor]/9, [expr.const]: the destructor of a const parameter modifies
   the object, whose lifetime as a const one has ended */
/* cxx-run-flags: -std=c++20 */
struct Text {
    int *held;
    constexpr explicit Text(int n) : held(new int(n)) {}
    constexpr Text(Text &&o) : held(o.held) { o.held = nullptr; }
    constexpr ~Text()
    {
        delete held;
        held = nullptr;
    }
};
constexpr int read(Text a, const Text b)
{
    Text c = static_cast<Text &&>(a);
    return *c.held + *b.held;
}
constexpr bool test() { return read(Text(1), Text(2)) == 3; }
static_assert(test());
int main() { return !test(); }
