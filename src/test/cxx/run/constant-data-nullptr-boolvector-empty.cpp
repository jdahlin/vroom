// [dcl.init], [expr.const]: constant data of std::nullptr_t, of a bool vector (a bit per lane) and of an empty array
typedef bool v8b __attribute__((ext_vector_type(8)));
consteval decltype(nullptr) f() { return nullptr; }
constexpr decltype(nullptr) p = f();
constexpr v8b bv = {true, false, true, false, false, false, false, true};
struct foo {};
extern "C" { const foo empty[] = {}; }
int main()
{
    if (p != nullptr)
        return 1;
    if (__builtin_bit_cast(unsigned char, bv) != 0x85)
        return 2;
    return sizeof empty != 0;
}
