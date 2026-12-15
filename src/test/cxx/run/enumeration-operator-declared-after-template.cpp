// [temp.dep.candidate]: an operator of an unscoped enumeration declared
// after the template, found by argument-dependent lookup at the
// instantiation, is an exact match and beats the built-in candidate's
// promotion (libstdc++'s operator& of _Ios_Fmtflags after
// __ostream_insert).
namespace n {
enum Flags { a = 1, b = 2, special = 8 };
enum Other { o };
constexpr Other operator&(Other l, Other) { return l; }
template <class T> int f(T x)
{
    return (x.get() & a) == special;
}
constexpr Flags operator&(Flags, Flags)
{
    return special;
}
} // namespace n
struct X {
    n::Flags get() const { return n::b; }
};
int main()
{
    return n::f(X{}) ? 0 : 1;
}
