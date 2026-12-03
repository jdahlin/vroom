/* [temp.expl.spec]/17: a member class of a class template specialization
   explicitly specialized after the specialization is named (the
   nested-name-specifier of the specialization instantiates it): the
   explicit specialization is the member's definition, the template's is
   not instantiated (LLVM's LoopAnalysisManagerFunctionProxy::Result) */
template <typename A, typename I, typename... Ex> class Proxy {
public:
    class Result {
    public:
        explicit Result(A &a)
            : a(&a)
        {
        }
        A *a;
        int kind() const { return 1; }
    };
    Result run(I &);
};
struct M { };
struct F { };
using PF = Proxy<M, F>;
template <> class PF::Result {
public:
    explicit Result(M &a, int extra)
        : a(&a)
        , extra(extra)
    {
    }
    M *a;
    int extra;
    int kind() const { return 2; }
};
template <> PF::Result PF::run(F &)
{
    static M m;
    return Result(m, 4);
}
int main()
{
    F f;
    PF p;
    PF::Result r = p.run(f);
    if (r.extra != 4 || r.kind() != 2)
        return 1;
    Proxy<F, M>::Result other(f);
    if (other.kind() != 1)
        return 2;
    return 0;
}
