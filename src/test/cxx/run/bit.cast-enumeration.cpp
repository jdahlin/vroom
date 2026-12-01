// [bit.cast]/1, [basic.types.general]/9: an enumeration is trivially
// copyable, so __builtin_bit_cast takes one (std::bit_cast of a V8 enum
// class, both ways), also in a constant expression.

enum class Flags : unsigned { kNone = 0, kA = 1, kB = 0x80000000u };
enum Small : unsigned char { s0, s7 = 7 };

constexpr unsigned bits(Flags f) { return __builtin_bit_cast(unsigned, f); }
static_assert(bits(Flags::kB) == 0x80000000u);
static_assert(__builtin_bit_cast(Flags, 1u) == Flags::kA);

unsigned runtime_bits(Flags f) { return __builtin_bit_cast(unsigned, f); }
Small from_byte(unsigned char c) { return __builtin_bit_cast(Small, c); }

int main()
{
    if (runtime_bits(Flags::kB) != 0x80000000u)
        return 1;
    if (from_byte(7) != s7)
        return 2;
    return 0;
}
