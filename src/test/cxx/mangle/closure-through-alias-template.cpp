/* [abi:closure-types]: "it is n-2 for the nth closure type (in lexical order)
   with that same <lambda-sig> and context": the type of a lambda-expression
   that an alias template names through another one counts once for each time
   it is written, not again where the type is checked to be valid */
//% flags -std=c++20
template <class T> using Takes = decltype([](T) {});
template <class T> using TakesPointer = Takes<T *>;
template <class T> using TakesTwice = TakesPointer<T *>;
template <class T> int count()
{
    static int calls = 0;
    return ++calls;
}
template <class T> int once()
{
    return count<TakesPointer<T>>();
}
template <class T> int several()
{
    return count<TakesPointer<T>>() + count<TakesPointer<T>>() +
           count<Takes<T *>>() + count<TakesTwice<T>>();
}
template <class T> int among_written()
{
    auto first = [](T *) {};
    TakesPointer<T> second;
    auto third = [](T *) {};
    return count<decltype(first)>() + count<TakesPointer<T>>() +
           count<decltype(second)>() + count<decltype(third)>();
}
template <class... T> int expanded()
{
    return (count<TakesPointer<T>>() + ...);
}
template <class T> struct Member {
    template <class U> int both()
    {
        return count<TakesPointer<U>>() + count<TakesPointer<T>>();
    }
};
int all()
{
    return once<int>() + several<int>() + among_written<int>() +
           expanded<int, char, int>() + Member<int>().both<char>();
}
// MANGLE: _Z5countIZ13among_writtenIiEivEUlPiE0_Eiv
// MANGLE: _Z5countIZ13among_writtenIiEivEUlPiE1_Eiv
// MANGLE: _Z5countIZ13among_writtenIiEivEUlPiE2_Eiv
// MANGLE: _Z5countIZ13among_writtenIiEivEUlPiE_Eiv
// MANGLE: _Z5countIZ4onceIiEivEUlPiE_Eiv
// MANGLE: _Z5countIZ7severalIiEivEUlPiE0_Eiv
// MANGLE: _Z5countIZ7severalIiEivEUlPiE1_Eiv
// MANGLE: _Z5countIZ7severalIiEivEUlPiE_Eiv
// MANGLE: _Z5countIZ7severalIiEivEUlPPiE_Eiv
// MANGLE: _Z5countIZ8expandedIJiciEEivEUlPcE_Eiv
// MANGLE: _Z5countIZ8expandedIJiciEEivEUlPiE0_Eiv
// MANGLE: _Z5countIZ8expandedIJiciEEivEUlPiE_Eiv
// MANGLE: _Z5countIZN6MemberIiE4bothIcEEivEUlPcE_Eiv
// MANGLE: _Z5countIZN6MemberIiE4bothIcEEivEUlPiE_Eiv
// MANGLE: _ZZ5countIZ13among_writtenIiEivEUlPiE0_EivE5calls
// MANGLE: _ZZ5countIZ13among_writtenIiEivEUlPiE1_EivE5calls
// MANGLE: _ZZ5countIZ13among_writtenIiEivEUlPiE2_EivE5calls
// MANGLE: _ZZ5countIZ13among_writtenIiEivEUlPiE_EivE5calls
// MANGLE: _ZZ5countIZ4onceIiEivEUlPiE_EivE5calls
// MANGLE: _ZZ5countIZ7severalIiEivEUlPiE0_EivE5calls
// MANGLE: _ZZ5countIZ7severalIiEivEUlPiE1_EivE5calls
// MANGLE: _ZZ5countIZ7severalIiEivEUlPiE_EivE5calls
// MANGLE: _ZZ5countIZ7severalIiEivEUlPPiE_EivE5calls
// MANGLE: _ZZ5countIZ8expandedIJiciEEivEUlPcE_EivE5calls
// MANGLE: _ZZ5countIZ8expandedIJiciEEivEUlPiE0_EivE5calls
// MANGLE: _ZZ5countIZ8expandedIJiciEEivEUlPiE_EivE5calls
// MANGLE: _ZZ5countIZN6MemberIiE4bothIcEEivEUlPcE_EivE5calls
// MANGLE: _ZZ5countIZN6MemberIiE4bothIcEEivEUlPiE_EivE5calls
