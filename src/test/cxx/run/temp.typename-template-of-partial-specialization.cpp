// [temp.names]/4: after typename a name before < is a template's, also where only a partial specialization has the
// member, and the primary template is not defined (Boost.OpenMethod's va_args).
template <class...> struct Arguments;
template <class Result> struct Arguments<Result> {
    using result = Result;
    template <class Id, class Function> using method = Function *;
};
struct Id;

static int twice(int n)
{
    return 2 * n;
}

typename Arguments<int>::method<Id, Arguments<int>::result(int)> chosen = twice;

template <class T>
typename Arguments<int>::method<Id, Arguments<int>::result(T)> choose(T)
{
    return twice;
}

int main()
{
    return chosen(3) != 6 || choose(1)(4) != 8;
}
