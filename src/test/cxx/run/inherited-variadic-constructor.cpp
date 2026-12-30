/* [class.default.ctor]/1: F(...) is a default constructor;
   [namespace.udecl]/16: a using-declaration brings it for other arguments */
// std: c++20
struct F {
    int n;
    F(...) : n(2)
    {
    }
};
struct G : F {
    using F::F;
};
struct H : G {
    using G::G;
};
struct K {
    int n;
    K() : n(4)
    {
    }
    K(...) : n(5)
    {
    }
};
struct L : K {
    using K::K;
};
int main()
{
    G g{3};
    H h{1.5};
    G d;
    L l{3};
    return g.n + h.n + d.n + l.n - 11;
}
