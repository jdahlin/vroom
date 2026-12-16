// [abi:expressions] `iterator{x}` in a member template's return type, iterator
// a member typedef: tl <type> <expression>* E with the type the typedef names
// (libstdc++'s std::set::find for a transparent comparison).
struct It {
    It(int) {}
};
struct T {
    int find_tr(int) const { return 1; }
};
struct S {
    using iterator = It;
    T t;
    template <class K> auto a(const K &x) -> decltype(iterator{x})
    {
        return iterator{x};
    }
    template <class K> auto c(const K &x) -> decltype(iterator{t.find_tr(x)})
    {
        return iterator{t.find_tr(x)};
    }
};
int main()
{
    S s;
    s.a(1);
    s.c(1);
}

// MANGLE: _ZN1S1aIiEEDTtl2Itfp_EERKT_
// MANGLE: _ZN1S1cIiEEDTtl2ItcldtdtdefpT1t7find_trfp_EEERKT_
