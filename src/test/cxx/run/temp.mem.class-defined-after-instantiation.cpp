/* [temp.mem]/1, [temp.point]/4: a member class template defined outside its
   class after the class was instantiated.  Boost.OpenMethod's
   registry::compiler */
template <class... P> struct Registry {
    template <class... O> struct Compiler;
};
struct Default : Registry<int> {
};
Registry<char> instantiated;
Registry<char>::Compiler<int> *named;
template <class R, class... O> int compile(O... options)
{
    typename R::template Compiler<O...> compiler(options...);
    return compiler.count;
}
template <class... P>
template <class... O>
struct Registry<P...>::Compiler {
    int count;
    Compiler(O...) : count(sizeof...(O) * 10 + sizeof...(P)) {}
};

int main()
{
    if (compile<Default>(1, 2) != 21 || compile<Default>() != 1)
        return 1;
    Registry<char>::Compiler<int> known(1);
    named = &known;
    return named->count - 11;
}
