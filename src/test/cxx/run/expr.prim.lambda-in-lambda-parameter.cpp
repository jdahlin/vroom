/* [expr.prim.lambda.closure]/2: a lambda-expression in the parameters or the
   return type of another one is of the scope around both, in an instantiation
   too: its closure type is no member of the other's, whose name has it as a
   parameter type */
//% flags -std=c++20
template <class T> using Takes = decltype([](T) { return int(sizeof(T)); });
template <class T> using Gives = decltype([]() -> T * { return nullptr; });
template <class T>
using Generic = decltype([](auto a, T) { return int(sizeof(a)); });
template <class T> int count()
{
    static int calls = 0;
    return ++calls;
}
template <class T> int of_pointer()
{
    return count<Takes<Takes<T> *>>();
}
template <class T> int of_value()
{
    return count<Takes<Takes<T>>>();
}
template <class T> int three_deep()
{
    return count<Takes<Takes<Takes<T> *> *>>();
}
template <class T> int of_return()
{
    return count<Gives<Takes<T>>>() + count<Takes<Gives<T> *>>();
}
template <class T> int of_generic()
{
    return count<Generic<Takes<T> *>>() + Generic<Takes<T> *>{}('a', nullptr);
}
template <class T> int called()
{
    return Takes<Takes<T> *>{}(nullptr) == int(sizeof(void *));
}
template <class T> struct Member {
    Takes<Takes<T> *> held;
    static int counted()
    {
        return count<Takes<Takes<T> *>>();
    }
    int call()
    {
        return held(nullptr) == int(sizeof(void *));
    }
};
int main()
{
    if (of_pointer<int>() != 1 || of_value<int>() != 1 ||
        three_deep<int>() != 1)
        return 1;
    if (of_return<int>() != 2 || of_generic<int>() != 2)
        return 2;
    if (!called<int>())
        return 3;
    /* (each specialization's own) */
    if (of_pointer<char>() != 1 || of_pointer<char>() != 2)
        return 4;
    Member<int> member;
    return Member<int>::counted() != 1 || !member.call();
}
