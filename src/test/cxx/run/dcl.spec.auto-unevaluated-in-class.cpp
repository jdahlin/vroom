/* [dcl.spec.auto]/12: the use of a specialization of deduced return type in
   an unevaluated operand instantiates its definition: a data member of the
   decltype of a call. */
template <class T> auto half()
{
    T n = 6;
    return n / 2;
}
struct Kept {
    struct Tag {};
    decltype(half<int>()) whole;
    decltype(half<double>()) part;
};
int main()
{
    Kept k{half<int>(), half<double>()};
    return !(sizeof(Kept) == 16 && k.whole == 3 && k.part == 3.0);
}
