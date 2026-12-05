// [class.member.lookup], [temp.dep]/3: Checker<ASTDecl<Decl>>'s bases are
// its arguments (class Checker : Checks...), never Decl, a class named
// inside one of them: Decl's data member Loc does not hide the namespace's
// class Loc in a member of a class derived from it (clang's
// CheckObjCDealloc.cpp).
namespace ento {
struct Loc {
    int v;
};
struct SVal {
    int k = 3;
    template <typename T> T getAs() const { return T{k}; }
};
} // namespace ento
using namespace ento;
struct Decl {
    int Loc = 0;
};
template <typename D> struct ASTDecl {
    static int handles(const D *d) { return d->Loc; }
};
template <typename... Checks> struct Checker : public Checks... {};
namespace {
struct Z : public Checker<ASTDecl<Decl>> {
    int g() const;
};
} // namespace
int Z::g() const
{
    SVal v;
    Loc l = v.getAs<Loc>();
    return l.v + static_cast<int>(sizeof(Loc));
}
int main()
{
    Decl d;
    return Z().g() == 3 + static_cast<int>(sizeof(int)) && !Z::handles(&d)
               ? 0
               : 1;
}
