struct state {
};
struct __attribute__((visibility("hidden"))) hidden {
};
namespace library __attribute__((visibility("default")))
{
template <class T> struct facet {
    static int id;
    static int get()
    {
        return 4;
    }
    static int here()
    {
        return 1;
    }
    template <class U> static int member()
    {
        return 8;
    }
};
template <class T> int facet<T>::id = 5;
template <> struct facet<state> {
    static int id;
    static int get();
};
int facet<state>::id = 2;
int facet<state>::get()
{
    return 3;
}
template struct facet<state *>;
template struct facet<state **>;
template struct facet<hidden>;
template <class T> int function()
{
    return 6;
}
template int function<state>();
template <class T> int variable = 7;
template int variable<state>;
template int facet<int>::member<state>();
}
template <class T> struct outside {
    static int get()
    {
        return 9;
    }
};
template struct outside<state>;
