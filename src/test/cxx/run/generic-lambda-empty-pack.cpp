// [temp.variadic]: a generic lambda's parameter pack of no elements, expanded
// in its body, in a function and in a class template's member.
int count() { return 1; }
int count(int a, int b) { return a + b; }

struct R {
    int Reduce() { return 7; }
    int Reduce(int a) { return a; }
};

template <class T> struct holder {
    R r;
    R *self() { return &r; }
    int none() { auto l = [a = self()](auto... args) { return a->Reduce(args...); }; return l() * 10 + l(2); }
};

int main()
{
    auto l = [](auto... args) { return count(args...) * 100 + int(sizeof...(args)); };
    holder<int> h;
    if (l() != 100 || l(2, 3) != 502)
        return 1;
    return h.none() == 72 ? 0 : 2;
}
