/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3, [dcl.spec.auto]/12: in a member of the current
   instantiation, a call of a member declared with a placeholder return type
   is type-dependent, its type known at instantiation: named calls, the
   begin() and end() of a range-for, and operators */
struct It {
    int i;
    int operator*() const
    {
        return i;
    }
    It &operator++()
    {
        ++i;
        return *this;
    }
    bool operator!=(It other) const
    {
        return i != other.i;
    }
};

int pick(int)
{
    return 1;
}
int pick(long)
{
    return 2;
}

template <class T> struct Range {
    int sum() const
    {
        int s = 0;
        for (auto i : *this)
            s += i;
        for (int i : *this)
            s += i;
        return s;
    }
    auto begin() const
    {
        return It{0};
    }
    auto end() const
    {
        return It{4};
    }
};

template <class T> struct Calls {
    T v = 3;
    int before()
    {
        auto x = one();
        return x + this->one() + Calls::one() + (*this).one();
    }
    auto one()
    {
        return 1;
    }
    int after()
    {
        auto x = one();
        return x + this->one();
    }
    static auto two()
    {
        return 2;
    }
    decltype(auto) ref()
    {
        return (v);
    }
    int assigned()
    {
        ref() = 5;
        return v + two() + Calls::two();
    }
    template <class U> auto same(U u)
    {
        return u;
    }
    int member_template()
    {
        return same(1) + this->template same<int>(2) + same<char>(3);
    }
    auto wide()
    {
        return 1L;
    }
    int overloaded(Calls &other)
    {
        return pick(wide()) + pick(this->wide()) + pick(other.wide());
    }
};

template <class T> struct Operators {
    int use(Operators &o)
    {
        return (o + o) + o[2] + o(3) + *o + (-o) + (o == o);
    }
    auto operator+(const Operators &)
    {
        return 1;
    }
    auto operator[](int i)
    {
        return i;
    }
    auto operator()(int i)
    {
        return i;
    }
    auto operator*()
    {
        return 4;
    }
    auto operator-()
    {
        return 5;
    }
    auto operator==(const Operators &) const
    {
        return true;
    }
};

int main()
{
    Range<int> range;
    if (range.sum() != 12)
        return 1;
    Calls<int> calls;
    if (calls.before() != 4 || calls.after() != 2)
        return 2;
    if (calls.assigned() != 9 || calls.member_template() != 6 ||
        calls.overloaded(calls) != 6)
        return 3;
    Operators<int> o;
    if (o.use(o) != 16)
        return 4;
    return 0;
}
