/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.class.deduct]/1: a constructor whose parameter's type calls a static member function of the
// class (WTF's EnumSet)
extern "C" int printf(const char *, ...);
template <unsigned long long N> struct Sized; template <> struct Sized<8> { using Type = unsigned long long; };
template <> struct Sized<1> { using Type = unsigned char; };
template <class E> struct EnumSet {
    static constexpr unsigned long long size() { if constexpr (requires { E::Last; }) return 1; return 8; }
    using Storage = Sized<size()>::Type;
    constexpr EnumSet(E e) : bits(1u << int(e)) {}
    Storage bits{0};
    enum Tag { Raw };
    constexpr EnumSet(Storage r, E, Tag) : bits(r) {}
};
enum class A { X, Y }; enum class B { X, Last };
int main() { EnumSet a{A::Y}; EnumSet b(B::Last); EnumSet c(9, B::X, EnumSet<B>::Raw); printf("%d %d %d %d\n", int(sizeof a), int(sizeof b), int(a.bits + b.bits), c.bits); }
