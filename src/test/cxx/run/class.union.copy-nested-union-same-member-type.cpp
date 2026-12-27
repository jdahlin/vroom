/* [class.copy.ctor]/14, [expr.const]/5.9: a member that holds a union is
   copied into the union member being initialized, not into another of the
   same type at its offset (Boost.System's result<error_code>) */
struct Code {
    union {
        int number;
        char byte;
    };
    int category;
    constexpr Code() : number(3), category(1)
    {
    }
};
union Inner {
    int none;
    Code code;
    constexpr Inner(const Code &c) : code(c)
    {
    }
};
union Outer {
    Code first;
    Inner second;
    constexpr Outer(const Code &c) : second(c)
    {
    }
};
constexpr Code three;
constexpr Outer copied(three);
static_assert(copied.second.code.number == 3);
static_assert(copied.second.code.category == 1);

int main()
{
    return copied.second.code.number != 3;
}
