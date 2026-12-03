// [over.over]/1-3, [expr.prim.id.qual]/2: a static member function template
// named without arguments through a class template's specialization
// (S<char>::dispatch, ProxySpec<CI>::dispatch of LLVM's COFFPlatform.cpp):
// the target type, an initialized pointer or a parameter, deduces its
// template arguments.
namespace sps {
template <typename CI, typename SigT = typename CI::Sig> class Spec;

template <typename CI, typename Ret, typename... Args>
class Spec<CI, Ret(Args...)> {
public:
    template <typename E>
    static int dispatch(E e, int x)
    {
        return int(e) + x + sizeof...(Args);
    }
};
} // namespace sps

namespace ci {
struct Boot {
    using Sig = void(int, int);
};
} // namespace ci

struct Proxy {
    int (*fn)(char, int);
    int run(char c) const { return fn(c, 10); }
    Proxy(int (*f)(char, int), int) : fn(f) {}
};

static int apply(int (*f)(long, int), long v)
{
    return f(v, 100);
}

int main()
{
    using sps::Spec;
    Proxy p(Spec<ci::Boot>::dispatch, 0);
    if (p.run(1) != 13)
        return 1;
    int (*q)(short, int) = Spec<ci::Boot>::dispatch;
    if (q(2, 20) != 24)
        return 2;
    if (apply(Spec<ci::Boot>::dispatch, 3) != 105)
        return 3;
    return 0;
}
