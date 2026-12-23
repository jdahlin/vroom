/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.protected]/1: a protected non-static data member named with its
   class's name in a member of a derived class is named through *this */
struct Base {
  protected:
    int code = 3;
};

struct State : Base {
    int get() const
    {
        return Base::code;
    }
};

template <class C> struct Matcher : Base {
    int get() const
    {
        return Base::code;
    }
    void set(int n)
    {
        Base::code = n;
    }
};

int main()
{
    State s;
    Matcher<char> m;
    m.set(4);
    return s.get() + m.get() - 7;
}
