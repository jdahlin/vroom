/* [namespace.udecl], [over.match.oper]/3: a block-scope using-declaration
   of a global operator beside argument-dependent lookup (gtest's
   Message::operator<<: using ::operator<<) */
struct OS { int n = 0; };
struct G { int v; };
OS &operator<<(OS &o, const G &g) { o.n += g.v; return o; }
namespace t {
struct P { int v; };
OS &operator<<(OS &o, const P &p) { o.n += 10 * p.v; return o; }
struct M {
    OS os;
    template <class T> M &operator<<(const T &val)
    {
        using ::operator<<;
        os << val;
        return *this;
    }
};
}
int main()
{
    t::M m;
    m << G{1} << t::P{2};
    return m.os.n == 21 ? 0 : 1;
}
