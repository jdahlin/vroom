/* [class.access]/4: the names in a member alias template's type are checked
   where it is declared: its class is the friend, whatever class template
   names the alias with arguments that are dependent there (Boost.Unordered's
   node_handle_access) */
template <class Policy> struct Handle {
  protected:
    using element = typename Policy::element;
    friend struct Access;
};
struct Access {
    template <class Policy>
    using element = typename Handle<Policy>::element;
    template <class Policy>
    using pointer = typename Handle<Policy>::element *;
};
struct Ints {
    using element = int;
};

template <class Policy> class Emplacer {
    using access = Access;
    using element = access::element<Policy>;
    element stored;

  public:
    explicit Emplacer(element x) : stored(x)
    {
    }
    template <class Other> int sum(Access::element<Other> x)
    {
        typename access::pointer<Other> p = &x;
        return stored + *p;
    }
    int operator()(Access::element<Policy> &&x)
    {
        return stored - x;
    }
};

int main()
{
    Emplacer<Ints> e(5);
    if (e(3) != 2)
        return 1;
    if (e.sum<Ints>(4) != 9)
        return 2;
    return 0;
}
