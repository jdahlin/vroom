// [dcl.fct.default], [expr.prim.lambda.closure]: a generic lambda with a default argument inside a function template specialization (llvm-objdump COFFDump.cpp printPEHeader)
template <class H> int dump(const H &h)
{
    auto print = [](const char *k, auto v, int scale = 2) { return (k[0] == 'a' ? 100 : 0) + v * scale; };
    return print("a", h.x) + print("b", h.x, 3);
}
struct Hdr { int x; };
int main()
{
    Hdr h{1};
    return dump(h) == 105 ? 0 : 1;
}
