// [dcl.fct.default]: a lambda's default argument in a template's
// specialization, in a function template and a class template's member.
template <class Fn> int call(Fn fn) { return fn(1) + fn(1, 2); }

template <class T> struct holder {
    static constexpr int k = sizeof(T);
    int base = 100;
    int member(int m)
    {
        return call([this, m](int a, int old = 0) { return a * 10 + old + m + base; });
    }
    int dependent() { return call([](int a, int old = k + int(sizeof(T))) { return a + old; }); }
};

template <class T> int function(int m)
{
    return call([m](int a, T old = T(4)) { return a * 10 + int(old) + m; });
}

int main()
{
    holder<int> h;
    return function<int>(1) == 28 && h.member(1) == 224 && h.dependent() == 12 ? 0 : 1;
}
