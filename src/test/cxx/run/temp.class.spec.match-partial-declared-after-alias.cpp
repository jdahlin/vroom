/* [temp.class.spec.match], [temp.inst]/2: an alias names a specialization
   of a class template that is declared only; a partial specialization
   declared later matches it, and the base-specifier that needs the class
   complete defines it from that one (LLVM's ValueProfileCollector.cpp:
   using PluginChainFinal = PluginChain<...>; before PluginChain<P, Ts...>). */
template <class... Ts> class Chain;
using Final = Chain<int, long>;
using Single = Chain<char>;

template <> class Chain<> {
public:
    int count;
    Chain(int start) : count(start) {}
    int get() { return count; }
};

template <class P, class... Ts> class Chain<P, Ts...> : public Chain<Ts...> {
public:
    P value;
    Chain(int start) : Chain<Ts...>(start), value(P(sizeof(P))) {}
    int get() { return 1 + Chain<Ts...>::get(); }
};

class Impl : public Final {
public:
    using Final::Final;
};

struct One : Single {
    One() : Single(10) {}
};

int main()
{
    Impl i(5);
    if (i.get() != 7)
        return 1;
    if (i.value != 4)
        return 2;
    One o;
    if (o.get() != 11)
        return 3;
    return 0;
}
