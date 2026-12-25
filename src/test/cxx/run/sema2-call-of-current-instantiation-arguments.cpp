/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep]/2, [temp.dep.expr]: a template-id called with an object of the
   current instantiation waits for the specialization */
namespace ns {
template <class... T> struct Tuple;
template <int I, class... T> int &get(Tuple<T...> &t)
{
    return t.value;
}
template <class... T> struct Tuple {
    int value;
    void set(int x)
    {
        ns::get<0>(*this) = x;
    }
    int read()
    {
        return get<0>(*this) + ns::get<1>(*this);
    }
};
} // namespace ns

int main()
{
    ns::Tuple<int, char> t{0};
    t.set(5);
    return t.read() - 10;
}
