// [class.copy.assign]/10, [expr.const]: copying a union that has no active
// member in a constant expression (absl and protobuf destructors; V8's protobuf)
union U { int a; char b; constexpr U() {} };
constexpr int f() { U x; U y; y.a = 1; y = x; return 0; }
static_assert(f() == 0, "");
struct S { U u; constexpr S() {} };
constexpr int g() { S s; S t; t.u.a = 2; t = s; return 5; }
static_assert(g() == 5, "");
int main()
{
    if (f() + g() != 5)
        return 1;
    return 0;
}
