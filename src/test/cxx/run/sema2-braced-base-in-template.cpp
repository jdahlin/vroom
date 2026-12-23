/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.abstract]/2, [class.base.init]: a braced mem-initializer of an
   abstract base whose arguments a template's specialization makes */
struct Interface {
    bool a, b;
    virtual int get() const = 0;
    Interface(bool x, bool y) : a(x), b(y)
    {
    }
};

template <class M> struct Match : Interface {
    Match(const M &m) : Interface{true, m.match()}
    {
    }
    int get() const override
    {
        return a + b * 2;
    }
};

struct Yes {
    bool match() const
    {
        return true;
    }
};

int main()
{
    Yes yes;
    Match<Yes> m(yes);
    return m.get() - 3;
}
