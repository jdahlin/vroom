/* [expr.const]/13, [class.temporary]/4: the object of a discarded immediate
   invocation is a temporary: its destructor runs, on the value computed
   (of a function's too: clang leaves that one out, GCC does not). */
int destroyed;
struct Counted {
    int first, second;
    consteval Counted(int a, int b) : first(a), second(b)
    {
    }
    constexpr ~Counted()
    {
        if (!__builtin_is_constant_evaluated())
            destroyed = destroyed * 100 + first * 10 + second;
    }
};
consteval Counted made(int a)
{
    return Counted(a, a + 1);
}

int main()
{
    Counted{1, 2};
    if (destroyed != 12)
        return 1;
    destroyed = 0;
    made(3);
    if (destroyed != 34)
        return 2;
    destroyed = 0;
    (void)Counted(4, 2);
    if (destroyed != 42)
        return 3;
    return 0;
}
