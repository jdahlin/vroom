/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [temp.res]/8: a member function of a class template returns a member class
   of it that is defined later (libc++'s filter_view::begin) */
struct P { int v; };
template <class V> class F {
    class It;
    int data = 5;

public:
    It begin()
    {
        return {*this, data};
    }
    It first()
    {
        It it = begin();
        return it;
    }
    int sum()
    {
        return first().get() * 2;
    }
};
template <class V> class F<V>::It {
    F *of;
    int v;

public:
    It(F &f, int v) : of(&f), v(v) {}
    int get() const
    {
        return v;
    }
};
int main()
{
    F<int> f;
    return f.sum() != 10;
}
