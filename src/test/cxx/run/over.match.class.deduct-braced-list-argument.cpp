/* [over.match.class.deduct], [temp.deduct.call]/1: a braced-init-list
   argument of the parenthesized initializer deduces the template parameters
   of a guide whose parameter is an array reference (T (&)[N]): T from the
   elements, N from their number (LLVM's ArrayRef({&A, &B})) */
typedef decltype(sizeof 0) size_type;
template <typename T> struct R {
    size_type count;
    R(const T &)
        : count(1)
    {
    }
    template <size_type N>
    R(const T (&)[N])
        : count(N)
    {
    }
};
struct C { };
int main()
{
    C a, b, c;
    R r1({ &a, &b });
    if (r1.count != 2)
        return 1;
    R r2 = R({ &a, &b, &c });
    if (r2.count != 3)
        return 2;
    return 0;
}
