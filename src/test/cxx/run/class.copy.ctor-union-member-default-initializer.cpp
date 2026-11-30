// [class.copy.ctor]/10.1: a union's implicit copy constructor is deleted
// when a variant member has a non-trivial copy constructor; a member whose
// class has a default member initializer (so a non-trivial default
// constructor) still copies trivially (V8's Float32 in
// turboshaft::ConstantOp::Storage).
struct Bits {
    constexpr Bits() = default;
    explicit constexpr Bits(unsigned b) : bits(b) {}
    unsigned bits = 0;
};

union Storage {
    unsigned long long integral;
    Bits bits;
    Storage(unsigned long long i = 0) : integral(i) {}
    Storage(Bits b) : bits(b) {}
};

struct Op {
    Op(Storage s) : storage(s) {}
    Storage storage;
};

int main()
{
    Op a(Storage(Bits(7)));
    Op b = a;
    Storage c = b.storage;
    return !(c.bits.bits == 7);
}
