// [dcl.fct.default]/6: a default argument of an out-of-class constructor
// definition is added to the class's declaration's: calls after the
// definition may leave it out (llvm's AsmParser(..., unsigned CB = 0)), and
// it may name the class's members (analysed in the class's scope)
namespace {
struct Parser {
    int buffer, context;
    static const int main_id = 7;
    Parser(int ctx, int cb);
    int id() const { return buffer * 10 + context; }
};
} // namespace

Parser::Parser(int ctx, int cb = main_id) : buffer(cb), context(ctx) {}

struct Two {
    int a, b;
    Two(int x, int y, int z);
};
Two::Two(int x, int y = 2, int z = 3) : a(x + y), b(z) {}

int main()
{
    Parser explicit_buffer(1, 4);
    Parser main_buffer(2);
    Two t(1);
    Two u(1, 5);
    if (explicit_buffer.id() != 41 || main_buffer.id() != 72)
        return 1;
    if (t.a != 3 || t.b != 3 || u.a != 6 || u.b != 3)
        return 2;
    return 0;
}
