/* [dcl.init]/7, [expr.const]: a constexpr local default-initialized by an
   implicit constructor whose default member initializers name nothing
   (Highway's constexpr FileCaps kEmptyCaps), and [expr.ref]/6.1 a static
   member named through an empty parameter in a constant expression
   (algo_bench's if constexpr (func.kBench8)) */
struct caps {
    constexpr bool empty() const { return bits == 0; }
    unsigned bits = 0;
};
struct bench {
    static constexpr bool eight = true;
};
template <class F> int run(F func)
{
    if constexpr (func.eight)
        return 1;
    else
        return 2;
}
int main()
{
    constexpr caps none;
    static_assert(none.empty(), "default empty");
    return run(bench()) == 1 ? 0 : 1;
}
