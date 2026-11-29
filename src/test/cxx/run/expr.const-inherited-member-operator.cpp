/* [over.match.funcs]/4, [expr.const]/5: a member operator of a base class,
   called on a constexpr object of the derived class in a constant
   expression: its this is the base class subobject. */
struct Code {
    constexpr bool operator==(const Code &o) const { return code == o.code; }
    constexpr int operator()() const { return code; }
    int code;
};
struct Reg : Code {};
constexpr Reg a{{6}};
constexpr Reg regs[] = {a, {{1}}};
static_assert(a == regs[0]);
static_assert(!(a == regs[1]));
static_assert(a() == 6);

int main()
{
    constexpr int n = a() + regs[1]();
    return n != 7;
}
