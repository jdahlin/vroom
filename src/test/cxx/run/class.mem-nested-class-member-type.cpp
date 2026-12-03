// [class.mem]/6, [basic.lookup.qual]: a member declared with a type named
// through an earlier nested class (LLVM's UBInfo::Kind parameter of a member
// function of AAUndefinedBehaviorImpl); the class's first reading, in which
// the nested class's own members are only collected, takes it for a name it
// cannot classify.
struct Impl {
    struct UBInfo {
        enum Kind { A, B, C };
        Kind K;
        UBInfo(Kind K) : K(K) {}
    };

    int f(int x, UBInfo::Kind K) { return K == UBInfo::C ? x : 0; }
    int get() { return f(7, g.K) + h; }

    UBInfo::Kind kind() const { return g.K; }
    UBInfo g = UBInfo(UBInfo::C);
    int h = 1;
};

int main()
{
    Impl i;
    if (i.get() != 8)
        return 1;
    if (i.kind() != Impl::UBInfo::C)
        return 2;
    if (i.f(5, Impl::UBInfo::A) != 0)
        return 3;
    return 0;
}
