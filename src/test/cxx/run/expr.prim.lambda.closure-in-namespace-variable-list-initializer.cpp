// [expr.prim.lambda.closure]/1: lambda-expressions in the braced initializer
// of a namespace-scope variable whose elements are initialized through a
// converting constructor template (LLVM's table of generator lambdas
// converted to std::function): overload resolution analyses each element
// more than once, and a lambda-expression is one closure type
namespace std
{ // as libc++'s: the compiler fills in the pointer and the length
template <class E> class initializer_list
{
    const E *begin_;
    decltype(sizeof 0) size_;

  public:
    constexpr initializer_list() noexcept : begin_(nullptr), size_(0) {}
    constexpr const E *begin() const noexcept
    {
        return begin_;
    }
    constexpr const E *end() const noexcept
    {
        return begin_ + size_;
    }
    constexpr decltype(sizeof 0) size() const noexcept
    {
        return size_;
    }
};
} // namespace std

template <class T> struct Fn;
template <class R> struct Fn<R()> {
    R (*call)();
    template <class F> Fn(F f) : call(f) {}
};

struct Gen {
    int name;
    Fn<int()> generate;
};

struct List {
    int total;
    List(std::initializer_list<Gen> il) : total(0)
    {
        for (const Gen *g = il.begin(); g != il.end(); ++g)
            total += g->name * g->generate.call();
    }
};

List table = {
    {1, []() { return 10; }},
    {2, []() { return 20; }},
};

int main()
{
    if (table.total != 50)
        return 1;
    return 0;
}
