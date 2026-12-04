// [dcl.spec.auto.general]/3: a placeholder in a trailing-return-type,
// -> auto, -> auto & and -> decltype(auto), the return type deduced from
// the return statements (llvm-exegesis's auto Tie() const -> auto)
struct Pair {
    int first;
    long second;
    auto sum() const -> auto { return first + second; }
    auto ref() -> auto & { return first; }
    auto same() -> decltype(auto) { return (second); }
};
auto twice(int x) -> auto { return x * 2; }
template <class T> auto half(T x) -> auto { return x / 2; }
// a placeholder in a pointer to member, T and U deduced from the target
// type around it ([temp.deduct.funcaddr]/2)
template <class T, class U> auto member() -> auto (T::*)(U)
{
    int (T::*result)(U) = &T::scaled;
    return result;
}
struct Scale {
    int by;
    int scaled(int x) { return x * by; }
};
int (Scale::*(*deduced)())(int) = member;
int (Scale::*(*explicit_)())(int) = member<Scale, int>;

int main()
{
    Pair p{3, 4};
    p.ref() = 5;
    p.same() += 1;
    long s = p.sum();
    static_assert(sizeof(p.sum()) == sizeof(long));
    static_assert(sizeof(twice(1)) == sizeof(int));
    if (s != 10 || p.first != 5 || p.second != 5)
        return 1;
    Scale three{3};
    if ((three.*deduced())(4) != 12 || (three.*explicit_())(5) != 15)
        return 2;
    return twice(3) + half(8) - 10;
}
