// std: c++20
/* [expr.const]/5.9 and clang's __builtin_constant_p: the operand that reads a
   member of a union that is not active is no constant expression, so the
   query is 0 in a constant evaluation, and 1 for the active member
   (libc++'s std::string asks it to tell its short form from the long one) */
struct Long {
    unsigned long size;
    char *data;
};
struct Short {
    unsigned char size;
    char data[23];
};
union Rep {
    Long l;
    Short s;
    constexpr Rep() : l() {}
};
constexpr bool active_is_constant()
{
    Rep r;
    return __builtin_constant_p(r.l.size) && !__builtin_constant_p(r.s.size);
}
static_assert(active_is_constant());
constexpr bool follows_the_write()
{
    Rep r;
    r.s.size = 3;
    return __builtin_constant_p(r.s.size) && !__builtin_constant_p(r.l.size);
}
static_assert(follows_the_write());
int main()
{
    return !(active_is_constant() && follows_the_write());
}
