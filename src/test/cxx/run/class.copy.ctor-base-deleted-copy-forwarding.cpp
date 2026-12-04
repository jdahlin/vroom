// [class.copy.ctor]/10.2: a class whose base's copy constructor is deleted
// has a deleted implicit copy constructor, which is no error unless used;
// [over.ics.rank]/3.2.3: its implicit move initializes the base through the
// base's forwarding constructor template (clang's
// OMPDeclarativeDirective<Decl> under OMPThreadPrivateDecl).
template <class T> T &&fwd(T &t) { return static_cast<T &&>(t); }
struct Decl {
    int k;
    Decl(int v) : k(v) {}
    Decl(const Decl &) = delete;
    Decl(Decl &&o) : k(o.k + 10) {}
};
template <typename U> struct Dir : U {
    template <typename... Params> Dir(Params &&...p) : U(fwd<Params>(p)...) {}
};
struct TP : Dir<Decl> {
    TP(int v) : Dir<Decl>(v) {}
};
int main()
{
    TP a(1);
    TP b(static_cast<TP &&>(a));
    return a.k == 1 && b.k == 11 ? 0 : 1;
}
