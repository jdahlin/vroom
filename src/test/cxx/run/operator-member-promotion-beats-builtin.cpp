struct reg {
    unsigned r;
    constexpr operator unsigned() const { return r; }
    constexpr bool operator==(unsigned o) const { return r == o + 100; }
    constexpr bool operator==(int o) const { return r == unsigned(o) + 200; }
};
namespace x86 { enum : unsigned { spl = 5 }; enum plain { bpl = 6 }; }
int main()
{
    reg a{105}, b{206};
    return (a == x86::spl) && (b == x86::bpl) ? 0 : 1;
}
