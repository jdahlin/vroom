/* [over.match.oper]/3.2, [namespace.udir]/6: the non-member candidates of
   operator== are the unqualified lookup's: a function template of a
   namespace a using-directive nominates and a function of the scope the
   directive is in are one overload set (LLVM's unit tests define
   operator== for a type of llvm::RISCVISAUtils at global scope) */
namespace lib {
struct V {
    unsigned a, b;
};
struct E {
    int k;
};
template <class T> bool operator==(const T *, const E &)
{
    return false;
}
} // namespace lib

using namespace lib;

bool operator==(const V &x, const V &y)
{
    return x.a == y.a && x.b == y.b;
}

static const V &get(const V &v)
{
    return v;
}

int main()
{
    V v = {2, 0};
    if (!(get(v) == (V{2, 0})))
        return 1;
    if (get(v) == (V{3, 0}))
        return 2;
    return 0;
}
