/* [abi:closure-types]: "it is n-2 for the nth closure type (in lexical order)
   with that same <lambda-sig> and context": a typedef-name's closure type has
   its number, and its context, where the typedef is declared, whether it is
   used after other lambda-expressions, in a class, or not at all.  Each static
   variable says whose body has the number */
//% flags -std=c++20
template <class T> using Named = decltype([](T) { static int named; return ++named; });
template <class T> using Other = decltype([](T) { static int other; return ++other; });
template <class T> int used_late()
{
    using A = Named<T>;
    auto written = [](T) { static int written; return ++written; };
    return A()(T()) + written(T());
}
template <class T> int reversed()
{
    using A = Named<T>;
    using B = Other<T>;
    int first = B()(T());
    return first + A()(T());
}
template <class T> int unused()
{
    using A = Named<T>;
    auto written = [](T) { static int written; return ++written; };
    return written(T());
}
template <class T> int count()
{
    static int calls;
    return ++calls;
}
template <class T> auto in_class()
{
    using A = Named<T>;
    struct Holder {
        A member;
    };
    return Holder{};
}
template <class T> int parameter()
{
    using A = Named<T>;
    auto call = [](A a) { return a(T()); };
    return call(A());
}
int all()
{
    return used_late<int>() + reversed<int>() + unused<int>() +
           count<decltype(in_class<int>().member)>() + parameter<int>();
}
// MANGLE: _Z3allv
// MANGLE: _Z5countIZ8in_classIiEDavEUliE_Eiv
// MANGLE: _Z6unusedIiEiv
// MANGLE: _Z8reversedIiEiv
// MANGLE: _Z9parameterIiEiv
// MANGLE: _Z9used_lateIiEiv
// MANGLE: _ZZ5countIZ8in_classIiEDavEUliE_EivE5calls
// MANGLE: _ZZ6unusedIiEivENKUliE0_clEi
// MANGLE: _ZZ8reversedIiEivENKUliE0_clEi
// MANGLE: _ZZ8reversedIiEivENKUliE_clEi
// MANGLE: _ZZ9parameterIiEivENKUliE_clEi
// MANGLE: _ZZ9parameterIiEivENKUlZS_IiEivEUliE_E_clES0_
// MANGLE: _ZZ9used_lateIiEivENKUliE0_clEi
// MANGLE: _ZZ9used_lateIiEivENKUliE_clEi
// MANGLE: _ZZZ6unusedIiEivENKUliE0_clEiE7written
// MANGLE: _ZZZ8reversedIiEivENKUliE0_clEiE5other
// MANGLE: _ZZZ8reversedIiEivENKUliE_clEiE5named
// MANGLE: _ZZZ9parameterIiEivENKUliE_clEiE5named
// MANGLE: _ZZZ9used_lateIiEivENKUliE0_clEiE7written
// MANGLE: _ZZZ9used_lateIiEivENKUliE_clEiE5named
