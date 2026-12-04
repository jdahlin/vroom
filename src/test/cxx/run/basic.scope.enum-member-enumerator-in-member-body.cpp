// [basic.scope.enum], [class.mem]/6: in a member function's body, a member
// enumeration's enumerator named E::X makes `C r(E::X);` a declaration
// with an initializer, for the parser too (clang's CGCallee::forBuiltin).
class CGCallee {
    enum class SpecialKind : unsigned long { Invalid, Builtin };
    enum Plain { A = 3, B };
    SpecialKind kind;
    int extra;
    explicit CGCallee(SpecialKind k) : kind(k), extra(0) {}
    CGCallee(Plain p, int) : kind(SpecialKind::Invalid), extra(p) {}

public:
    static CGCallee forBuiltin()
    {
        CGCallee result(SpecialKind::Builtin);
        return result;
    }
    static CGCallee forPlain()
    {
        CGCallee result(Plain::B, 0);
        return result;
    }
    bool builtin() const { return kind == SpecialKind::Builtin; }
    int value() const { return extra; }
};
int main()
{
    return CGCallee::forBuiltin().builtin() && CGCallee::forPlain().value() == 4
               ? 0
               : 1;
}
