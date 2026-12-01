// A member operator& of a class converting to a vector type only, with an
// integer operand: no built-in candidate competes (as clang).
typedef long long V __attribute__((__vector_size__(16)));

struct other {};

struct S {
    operator other() const { return other(); }
    V value;
    S(const V v) : value(v) {}
    S(unsigned char c) : value{c, c} {}
    operator const V &() const { return value; }
    S operator&(const S o) const { return S(value & o.value); }
};

int operator==(const S a, const S b) { return a.value[0] == b.value[0]; }

int main()
{
    S s(V{0x3c, 0x5a});
    if (!(s == 0x3c))
        return 2;
    return (s & 0x0F).value[1] == 0x0a ? 0 : 1;
}
