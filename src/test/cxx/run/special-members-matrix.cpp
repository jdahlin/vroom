// [class.default.ctor], [class.copy.ctor], [class.copy.assign], [class.dtor]:
// which special members of a class are usable, trivial and non-throwing, for
// each way to declare some of them (the rows) and each kind of member or base
// class M (the columns).  The masks, one bit for each trait of facts(), are
// clang's.
/* cxx-run-flags: -std=c++20 -w */
struct Triv {
    int i;
};
struct MoveOnly {
    MoveOnly() = default;
    MoveOnly(MoveOnly &&) = default;
    MoveOnly &operator=(MoveOnly &&) = default;
    int i;
};
struct NonTrivCopy {
    NonTrivCopy();
    NonTrivCopy(const NonTrivCopy &);
    NonTrivCopy &operator=(const NonTrivCopy &);
};
struct NcCopy {
    NcCopy();
    NcCopy(NcCopy &);
    NcCopy &operator=(NcCopy &);
};
class Private
{
    Private(const Private &) = default;
    Private &operator=(const Private &) = default;

  public:
    Private() = default;
};
struct Fwd {
    Fwd();
    template <class T> Fwd(T &&);
    template <class T> Fwd &operator=(T &&);
};
struct DelDtor {
    ~DelDtor() = delete;
};
struct Throwing {
    Throwing() noexcept(false);
    Throwing(Throwing &&) noexcept(false);
    Throwing(const Throwing &) noexcept;
    Throwing &operator=(const Throwing &) noexcept;
    Throwing &operator=(Throwing &&) noexcept(false);
};
struct Volatile {
    volatile int i;
};
struct ConstM {
    const int i = 1;
};
struct Ref {
    int &r;
};
template <bool B> struct ConstrT {
    ConstrT() = default;
    ConstrT(const ConstrT &)
        requires B
    = default;
    ConstrT(const ConstrT &)
        requires(!B)
    {
    }
    ConstrT &operator=(const ConstrT &)
        requires B
    = default;
    ConstrT &operator=(const ConstrT &)
        requires(!B)
    {
        return *this;
    }
    int i;
};
using Constr = ConstrT<false>;
using ConstrY = ConstrT<true>;template <class T> constexpr unsigned facts()
{
    const bool is[] = {
        __is_constructible(T), __is_constructible(T, T &),
        __is_constructible(T, const T &), __is_constructible(T, T),
        __is_constructible(T, const T), __is_trivially_constructible(T),
        __is_trivially_constructible(T, T &),
        __is_trivially_constructible(T, const T &),
        __is_trivially_constructible(T, T), __is_nothrow_constructible(T),
        __is_nothrow_constructible(T, T &),
        __is_nothrow_constructible(T, const T &),
        __is_nothrow_constructible(T, T), __is_assignable(T &, T &),
        __is_assignable(T &, const T &), __is_assignable(T &, T),
        __is_trivially_assignable(T &, T &),
        __is_trivially_assignable(T &, const T &),
        __is_trivially_assignable(T &, T), __is_nothrow_assignable(T &, T &),
        __is_nothrow_assignable(T &, const T &),
        __is_nothrow_assignable(T &, T), __is_trivially_copyable(T),
        __is_aggregate(T), __is_destructible(T)};
    unsigned all = 0;
    for (bool b : is)
        all = all << 1 | b;
    return all;
}
#define CASE(NAME, MEMBER, HEAD, BODY, MASK)                                   \
    namespace NAME##_##MEMBER                                                  \
    {                                                                          \
    using M = MEMBER;                                                          \
    HEAD{BODY};                                                                \
    static_assert(facts<X>() == MASK, #NAME " " #MEMBER);                      \
    }
#define ROW(NAME, HEAD, BODY, m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12) \
    CASE(NAME, Triv, HEAD, BODY, m0) \
    CASE(NAME, MoveOnly, HEAD, BODY, m1) \
    CASE(NAME, NonTrivCopy, HEAD, BODY, m2) \
    CASE(NAME, NcCopy, HEAD, BODY, m3) \
    CASE(NAME, Private, HEAD, BODY, m4) \
    CASE(NAME, Fwd, HEAD, BODY, m5) \
    CASE(NAME, DelDtor, HEAD, BODY, m6) \
    CASE(NAME, Throwing, HEAD, BODY, m7) \
    CASE(NAME, Volatile, HEAD, BODY, m8) \
    CASE(NAME, ConstM, HEAD, BODY, m9) \
    CASE(NAME, Ref, HEAD, BODY, m10) \
    CASE(NAME, Constr, HEAD, BODY, m11) \
    CASE(NAME, ConstrY, HEAD, BODY, m12)
ROW(member_none, struct X, M m;,
    0x1ffffff, 0x129924f, 0x1f00e03, 0x1800803, 0x1088007, 0x1f77fff, 0xffe, 0x1f06e33, 0x1ffffff, 0x1f7f007, 0xf77007, 0x1f88e03, 0x1ffffff)
ROW(member_dtor, struct X, ~X();M m;,
    0x1f0fffb, 0x1008003, 0x1f00e03, 0x1800803, 0x1008003, 0x1f07ffb, 0xffb, 0x1f07e3b, 0x1f0fffb, 0x1f0f003, 0xf07003, 0x1f08e03, 0x1f0fffb)
ROW(member_copy, struct X, X()=default;X(const X&)=default;M m;,
    0x1fffffd, 0x1088005, 0x1f00e01, 0x1000801, 0x1088005, 0x1f77ffd, 0xffc, 0x1f07e39, 0x1fffffd, 0x1f7f005, 0xf77005, 0x1f88e01, 0x1fffffd)
ROW(member_move, struct X, X()=default;X(X&&)=default;M m;,
    0x1299005, 0x1299005, 0x1200001, 0x1000001, 0x1088005, 0x1211005, 0x4, 0x1200001, 0x1299005, 0x1219005, 0x211005, 0x1288001, 0x1299005)
ROW(member_copyasg, struct X, X&operator=(const X&)=default;M m;,
    0x1ffffff, 0x1088007, 0x1f00e03, 0x1800003, 0x1088007, 0x1f77fff, 0xffe, 0x1f07e3b, 0x1ffffff, 0x1f7f007, 0xf77007, 0x1f88e03, 0x1ffffff)
ROW(member_moveasg, struct X, X&operator=(X&&)=default;M m;,
    0x108824f, 0x108824f, 0x1000203, 0x1000003, 0x1088007, 0x100024f, 0x24e, 0x1000203, 0x108824f, 0x1008007, 0x7, 0x1088203, 0x108824f)
ROW(member_ncopy, struct X, X()=default;X(X&)=default;M m;,
    0x18ccffd, 0x1088005, 0x1800e01, 0x1800801, 0x1088005, 0x1800ff9, 0xffc, 0x1804e39, 0x18ccffd, 0x184c005, 0x844005, 0x1888e01, 0x18ccffd)
ROW(member_tmpl, struct X, X();template<class T>X(T&&);M m;,
    0x1f33ffd, 0x1b1124d, 0x1f00e01, 0x1f00801, 0x1b00005, 0x1f33ffd, 0xffc, 0x1f02e31, 0x1f33ffd, 0x1f33005, 0x1f33005, 0x1f00e01, 0x1f33ffd)
ROW(member_virt, struct X, virtual void f();M m;,
    0x1f0fe39, 0x1209209, 0x1f00e01, 0x1800801, 0x1008001, 0x1f07e39, 0xe38, 0x1f06e31, 0x1f0fe39, 0x1f0f001, 0xf07001, 0x1f08e01, 0x1f0fe39)
ROW(member_both, struct X, X()=default;X(const X&)=default;X(X&&)=default;X&operator=(const X&)=default;X&operator=(X&&)=default;M m;,
    0x1fffffd, 0x129924d, 0x1f00e01, 0x1000001, 0x1088005, 0x1f77ffd, 0xffc, 0x1f06e31, 0x1fffffd, 0x1f7f005, 0xf77005, 0x1f88e01, 0x1fffffd)
ROW(base_none, struct X : M, ,
    0x1ffffff, 0x129924f, 0x1f00e03, 0x1800803, 0x1088007, 0x1f77fff, 0xffe, 0x1f06e33, 0x1ffffff, 0x1f7f007, 0xf77007, 0x1f88e03, 0x1ffffff)
ROW(base_dtor, struct X : M, ~X();,
    0x1f0fffb, 0x1008003, 0x1f00e03, 0x1800803, 0x1008003, 0x1f07ffb, 0xffb, 0x1f07e3b, 0x1f0fffb, 0x1f0f003, 0xf07003, 0x1f08e03, 0x1f0fffb)
ROW(base_copy, struct X : M, X()=default;X(const X&)=default;,
    0x1fffffd, 0x1088005, 0x1f00e01, 0x1000801, 0x1088005, 0x1f77ffd, 0xffc, 0x1f07e39, 0x1fffffd, 0x1f7f005, 0xf77005, 0x1f88e01, 0x1fffffd)
ROW(base_move, struct X : M, X()=default;X(X&&)=default;,
    0x1299005, 0x1299005, 0x1200001, 0x1000001, 0x1088005, 0x1211005, 0x4, 0x1200001, 0x1299005, 0x1219005, 0x211005, 0x1288001, 0x1299005)
ROW(base_copyasg, struct X : M, X&operator=(const X&)=default;,
    0x1ffffff, 0x1088007, 0x1f00e03, 0x1800003, 0x1088007, 0x1f77fff, 0xffe, 0x1f07e3b, 0x1ffffff, 0x1f7f007, 0xf77007, 0x1f88e03, 0x1ffffff)
ROW(base_moveasg, struct X : M, X&operator=(X&&)=default;,
    0x108824f, 0x108824f, 0x1000203, 0x1000003, 0x1088007, 0x100024f, 0x24e, 0x1000203, 0x108824f, 0x1008007, 0x7, 0x1088203, 0x108824f)
ROW(base_ncopy, struct X : M, X()=default;X(X&)=default;,
    0x18ccffd, 0x1088005, 0x1800e01, 0x1800801, 0x1088005, 0x1800ff9, 0xffc, 0x1804e39, 0x18ccffd, 0x184c005, 0x844005, 0x1888e01, 0x18ccffd)
ROW(base_tmpl, struct X : M, X();template<class T>X(T&&);,
    0x1f33ffd, 0x1b1124d, 0x1f00e01, 0x1f00801, 0x1b00005, 0x1f33ffd, 0xffc, 0x1f02e31, 0x1f33ffd, 0x1f33005, 0x1f33005, 0x1f00e01, 0x1f33ffd)
ROW(base_virt, struct X : M, virtual void f();,
    0x1f0fe39, 0x1209209, 0x1f00e01, 0x1800801, 0x1008001, 0x1f07e39, 0xe38, 0x1f06e31, 0x1f0fe39, 0x1f0f001, 0xf07001, 0x1f08e01, 0x1f0fe39)
ROW(base_both, struct X : M, X()=default;X(const X&)=default;X(X&&)=default;X&operator=(const X&)=default;X&operator=(X&&)=default;,
    0x1fffffd, 0x129924d, 0x1f00e01, 0x1000001, 0x1088005, 0x1f77ffd, 0xffc, 0x1f06e31, 0x1fffffd, 0x1f7f005, 0xf77005, 0x1f88e01, 0x1fffffd)
ROW(array_none, struct X, M m[2];,
    0x1ffffff, 0x129924f, 0x1f00e03, 0x1800803, 0x1088007, 0x1f77fff, 0xffe, 0x1f06e33, 0x1ffffff, 0x1f7f007, 0xf77007, 0x1f88e03, 0x1ffffff)
ROW(array_dtor, struct X, ~X();M m[2];,
    0x1f0fffb, 0x1008003, 0x1f00e03, 0x1800803, 0x1008003, 0x1f07ffb, 0xffb, 0x1f07e3b, 0x1f0fffb, 0x1f0f003, 0xf07003, 0x1f08e03, 0x1f0fffb)
ROW(array_copy, struct X, X()=default;X(const X&)=default;M m[2];,
    0x1fffffd, 0x1088005, 0x1f00e01, 0x1000801, 0x1088005, 0x1f77ffd, 0xffc, 0x1f07e39, 0x1fffffd, 0x1f7f005, 0xf77005, 0x1f88e01, 0x1fffffd)
ROW(array_move, struct X, X()=default;X(X&&)=default;M m[2];,
    0x1299005, 0x1299005, 0x1200001, 0x1000001, 0x1088005, 0x1211005, 0x4, 0x1200001, 0x1299005, 0x1219005, 0x211005, 0x1288001, 0x1299005)
ROW(array_copyasg, struct X, X&operator=(const X&)=default;M m[2];,
    0x1ffffff, 0x1088007, 0x1f00e03, 0x1800003, 0x1088007, 0x1f77fff, 0xffe, 0x1f07e3b, 0x1ffffff, 0x1f7f007, 0xf77007, 0x1f88e03, 0x1ffffff)
ROW(array_moveasg, struct X, X&operator=(X&&)=default;M m[2];,
    0x108824f, 0x108824f, 0x1000203, 0x1000003, 0x1088007, 0x100024f, 0x24e, 0x1000203, 0x108824f, 0x1008007, 0x7, 0x1088203, 0x108824f)
ROW(array_ncopy, struct X, X()=default;X(X&)=default;M m[2];,
    0x18ccffd, 0x1088005, 0x1800e01, 0x1800801, 0x1088005, 0x1800ff9, 0xffc, 0x1804e39, 0x18ccffd, 0x184c005, 0x844005, 0x1888e01, 0x18ccffd)
ROW(array_tmpl, struct X, X();template<class T>X(T&&);M m[2];,
    0x1f33ffd, 0x1b1124d, 0x1f00e01, 0x1f00801, 0x1b00005, 0x1f33ffd, 0xffc, 0x1f02e31, 0x1f33ffd, 0x1f33005, 0x1f33005, 0x1f00e01, 0x1f33ffd)
ROW(array_virt, struct X, virtual void f();M m[2];,
    0x1f0fe39, 0x1209209, 0x1f00e01, 0x1800801, 0x1008001, 0x1f07e39, 0xe38, 0x1f06e31, 0x1f0fe39, 0x1f0f001, 0xf07001, 0x1f08e01, 0x1f0fe39)
ROW(array_both, struct X, X()=default;X(const X&)=default;X(X&&)=default;X&operator=(const X&)=default;X&operator=(X&&)=default;M m[2];,
    0x1fffffd, 0x129924d, 0x1f00e01, 0x1000001, 0x1088005, 0x1f77ffd, 0xffc, 0x1f06e31, 0x1fffffd, 0x1f7f005, 0xf77005, 0x1f88e01, 0x1fffffd)
ROW(variant_none, union X, M m;int z;,
    0x1ffffff, 0x129924f, 0x3, 0x3, 0x1088007, 0xf77fff, 0xffe, 0x3, 0x1ffffff, 0xf77007, 0xf77007, 0x1088003, 0x1ffffff)
ROW(variant_dtor, union X, ~X();M m;int z;,
    0x1f0fffb, 0x1008003, 0x3, 0x3, 0x1008003, 0xf07ffb, 0xffb, 0x3, 0x1f0fffb, 0xf07003, 0xf07003, 0x1008003, 0x1f0fffb)
ROW(variant_copy, union X, X()=default;X(const X&)=default;M m;int z;,
    0x1fffffd, 0x1088005, 0x1, 0x1, 0x1088005, 0xf77ffd, 0xffc, 0x1, 0x1fffffd, 0xf77005, 0xf77005, 0x1088001, 0x1fffffd)
ROW(variant_move, union X, X()=default;X(X&&)=default;M m;int z;,
    0x1299005, 0x1299005, 0x1, 0x1, 0x1088005, 0x211005, 0x4, 0x1, 0x1299005, 0x211005, 0x211005, 0x1088001, 0x1299005)
ROW(variant_copyasg, union X, X&operator=(const X&)=default;M m;int z;,
    0x1ffffff, 0x1088007, 0x3, 0x3, 0x1088007, 0xf77fff, 0xffe, 0x3, 0x1ffffff, 0xf77007, 0xf77007, 0x1088003, 0x1ffffff)
ROW(variant_moveasg, union X, X&operator=(X&&)=default;M m;int z;,
    0x108824f, 0x108824f, 0x3, 0x3, 0x1088007, 0x24f, 0x24e, 0x3, 0x108824f, 0x7, 0x7, 0x1088003, 0x108824f)
ROW(variant_ncopy, union X, X()=default;X(X&)=default;M m;int z;,
    0x18ccffd, 0x1088005, 0x1, 0x1, 0x1088005, 0xff9, 0xffc, 0x1, 0x18ccffd, 0x844005, 0x844005, 0x1088001, 0x18ccffd)
ROW(variant_tmpl, union X, X();template<class T>X(T&&);M m;int z;,
    0x1f33ffd, 0x1b1124d, 0x1b00001, 0x1700001, 0x1b00005, 0x1f33ffd, 0xffc, 0x1b00001, 0x1f33ffd, 0x1f33005, 0x1f33005, 0x1b00001, 0x1f33ffd)
ROW(variant_both, union X, X()=default;X(const X&)=default;X(X&&)=default;X&operator=(const X&)=default;X&operator=(X&&)=default;M m;int z;,
    0x1fffffd, 0x129924d, 0x1, 0x1, 0x1088005, 0xf77ffd, 0xffc, 0x1, 0x1fffffd, 0xf77005, 0xf77005, 0x1088001, 0x1fffffd)
int main() { return 0; }
