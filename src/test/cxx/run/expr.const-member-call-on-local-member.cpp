// [expr.const]/5.3, /13: a member function called on a member (of class
// type) of a non-constexpr local variable that reads nothing of it is a
// constant expression (LLVM's DXContainerEmitter.cpp:
// static_assert(PSV.OutputVectorMasks.size() == PSV.InputOutputMap.size())).
template <typename T, unsigned N> struct Arr {
    T data[N];
    constexpr unsigned size() const noexcept { return N; }
};
struct Info {
    Arr<int, 4> A;
    Arr<long, 4> B;
    Arr<char, 3> C;
};

int use(int x)
{
    Info p = {};
    p.A.data[1] = x;
    static_assert(p.A.size() == p.B.size());
    static_assert(p.A.size() == 4 && p.C.size() == 3);
    return int(p.A.size() + p.C.size()) + p.A.data[1];
}

int main()
{
    if (use(5) != 12)
        return 1;
    return 0;
}
