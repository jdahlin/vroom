/* cxx-run-flags: -std=c++20 -fsema2 */
/* [bit.cast]: arrays, a null pointer of any bytes; the rotations of an
   object converted to an integer */
namespace std
{
enum class byte : unsigned char {};
}
struct padded {
    char a;
    int b;
};
constexpr int indeterminate =
    (__builtin_bit_cast(std::byte[8], padded{1, 2}), 1);
constexpr bool null_of_any_bytes()
{
    struct bytes {
        unsigned char data[sizeof(void *)];
    };
    bytes from = __builtin_bit_cast(bytes, nullptr);
    decltype(nullptr) null = __builtin_bit_cast(decltype(nullptr), from);
    return null == nullptr;
}
static_assert(indeterminate == 1 && null_of_any_bytes());

struct word {
    unsigned value;
    operator unsigned() const
    {
        return value;
    }
};
struct count {
    operator int() const
    {
        return 4;
    }
};
const char text[] = u8"ab";
template <class T, class U> int typedefs(T t, U u)
{
    using same = T;
    using same = U;
    same sum = t + u;
    return sum;
}
int main()
{
    word w{0x80000001u};
    if (__builtin_stdc_rotate_left(w, count{}) != 0x18u)
        return 1;
    if (text[0] != 'a' || sizeof text != 3)
        return 2;
    if (typedefs(3, 4) != 7)
        return 3;
    return 0;
}
