/* [class.access.general]/4: of overloaded member function templates the one
   that overload resolution selects is checked, not the first declared.
   Boost.OpenMethod's fast_perfect_hash */
template <class R> class Hash
{
    template <class C, class... O> static int start(const C &, int &, O...)
    {
        return 1;
    }

  public:
    template <class C, class... O> static auto start(const C &, O...)
    {
        return 2;
    }
};
template <class R> struct Table {
    using hash = Hash<R>;
    template <class C> static int start(const C &c, long l)
    {
        return hash::start(c, l);
    }
};

int main() { return Table<int>::start(1, 2l) - 2; }
