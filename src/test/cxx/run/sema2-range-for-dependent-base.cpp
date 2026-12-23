/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/6: a range-for over an object of the current instantiation
   whose begin() and end() a dependent base has, here in a lambda too */
struct It {
    int i;
    int &operator*()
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
struct Plain {
};
template <class T> struct Sequence {
    It begin()
    {
        return It{0};
    }
    It end()
    {
        return It{4};
    }
};
template <class T> struct Automaton : Plain, Sequence<T> {
    int sum()
    {
        int s = 0;
        for (auto &x : *this)
            s += x;
        return s;
    }
    int in_lambda()
    {
        auto f = [this] {
            int s = 0;
            for (int x : *this)
                s += x;
            return s;
        };
        return f();
    }
};

int main()
{
    Automaton<int> a;
    return a.sum() + a.in_lambda() - 12;
}
