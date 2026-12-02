/* [temp.deduct.decl]/1: an explicit specialization of one of several function
   templates of a name, its template-id giving only some of the arguments and
   the rest deduced from the declared type (V8's
   BytecodeWriter::EmitOperand<kJumpTarget>(Label*, int)); the specialization,
   not the primary template, is called */
enum class K { a, b };
struct L {
    int p;
};
int r;
template <K k, typename T> void E(T v, int o);
template <typename T> void E(K k, T v, int o);
template <K k, typename T> void E(T v, int o)
{
    if constexpr (k == K::a)
        r = static_cast<int>(v);
    r += o;
}
template <> void E<K::a>(L *l, int o) { r = l->p + o; }

struct W {
    template <K k, typename T> void E(T v, int o);
    template <typename T> void E(K k, T v, int o);
    template <K k, typename T> void G(T v)
    {
        auto f = [&]<int i>() { E<k>(v, i); };
        f.template operator()<2>();
    }
    int r;
};
template <K k, typename T> void W::E(T v, int o)
{
    if constexpr (k == K::a)
        r = static_cast<int>(v);
    r += o;
}
template <> void W::E<K::a>(L *l, int o) { r = l->p + o; }

int main()
{
    L l{3};
    E<K::a>(&l, 1);
    E<K::b>(5, 1);
    if (r != 5)
        return 1;
    W w;
    w.G<K::a>(&l);
    if (w.r != 5)
        return 2;
    return 0;
}
