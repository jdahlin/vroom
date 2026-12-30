/* [abi:mangle.anonymous]: "the name of an anonymous union is the name of its
   first named data member"; one without any has none ([impl.clang]) */
inline int f()
{
    static union {
        int a;
        long b;
    };
    static union {
        union {
            int deeper;
        };
        int later;
    };
    {
        static int a = 1;
        a++;
    }
    static union {
        union {
        };
    };
    return a + deeper;
}
template <class T> int t()
{
    static union {
        int of_template;
        T other;
    };
    return ++of_template;
}
int use() { return f() + t<char>(); }
// MANGLE: _Z1fv
// MANGLE: _Z1tIcEiv
// MANGLE: _Z3usev
// MANGLE: _ZZ1fvE
// MANGLE: _ZZ1fvE1a
// MANGLE: _ZZ1fvE1a_0
// MANGLE: _ZZ1fvE6deeper
// MANGLE: _ZZ1tIcEivE11of_template
