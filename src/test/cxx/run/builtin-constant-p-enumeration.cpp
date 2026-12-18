// __builtin_constant_p of an enumeration operand (libc++'s std::format
// checks a basic_format_arg's enum class type this way).
enum class Kind : unsigned char { a, b };
struct Arg {
    Kind kind = Kind::a;
};

static int probe(const Arg &arg, Kind other)
{
    int result = 0;
    if (__builtin_constant_p(other))
        result |= 1;
    if (__builtin_constant_p(arg.kind))
        result |= 2;
    if (__builtin_constant_p(Kind::b))
        result |= 4;
    return result;
}

int main()
{
    Arg a;
    return (probe(a, Kind::b) & 4) == 4 ? 0 : 1;
}
