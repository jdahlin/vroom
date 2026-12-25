/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep]/1: in a class template's body the constraint of its own member
   template, whose default argument names the class's parameter, is the
   instantiation's to check, however the call names the template */
template <class T> concept Sized = requires(T &t) { t.size(); };
template <class T> concept Begins = requires(T &t) { t.begin(); };

template <class D> struct Interface {
    D &derived()
    {
        return static_cast<D &>(*this);
    }
    template <class E = D> bool empty() requires Sized<E> || Begins<E>
    {
        if constexpr (Sized<E>)
            return derived().size() == 0;
        else
            return false;
    }
    template <class E = D> static int which() requires Sized<E>
    {
        return 1;
    }
    template <class E = D> static int which() requires(!Sized<E>)
    {
        return 2;
    }
    template <class E = D> int front() requires Begins<E>
    {
        if (empty() || this->empty() || Interface::empty())
            return -1;
        return *derived().begin() + which();
    }
};

struct Both : Interface<Both> {
    int value = 40;
    int count = 1;
    int size()
    {
        return count;
    }
    int *begin()
    {
        return &value;
    }
};
struct Endless : Interface<Endless> {
    int value = 40;
    int *begin()
    {
        return &value;
    }
};

int main()
{
    Both both, none;
    none.count = 0;
    Endless endless;
    if (both.front() != 41 || none.front() != -1)
        return 1;
    return endless.front() - 42;
}
