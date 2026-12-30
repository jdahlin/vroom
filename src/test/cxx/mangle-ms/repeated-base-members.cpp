// [conv.mem]/2: pointers to a member of a base class that the class has twice are two arguments
// (clang gives both one name, and cl has no constant expression of them: the names are ours)
struct Base { int n; void get() {} };
template <int N> struct Mid : Base { int own; };
struct Derived : Mid<0>, Mid<1> {};
constexpr int Derived::*first = (int Mid<0>::*)&Mid<0>::n;
constexpr int Derived::*second = (int Mid<1>::*)&Mid<1>::n;
constexpr void (Derived::*call)() = (void (Mid<1>::*)()) & Base::get;
template <int Derived::*P> void data() {}
template <void (Derived::*P)()> void function() {}
void use()
{
    data<first>();
    data<second>();
    function<call>();
}
// MANGLE: ??$data@$0A@@@YAXXZ
// MANGLE: ??$data@$07@@YAXXZ
// MANGLE: ??$function@$H?get@Base@@QEAAXXZ7@@YAXXZ
