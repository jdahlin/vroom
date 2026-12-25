/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: in a class template too, a nested class's default member
   initializer waits for the outermost class: it names a later member, and
   one that needs the enclosing template's own initializers (libc++'s
   BigInt::Division) is the instantiation's */
template <class T> struct outer {
    struct inner {
        int id = outer::invalid;
        outer *self = nullptr;
    };
    static constexpr int invalid = 41;
    inner first;
    T value = T(1);
};
template <int N> struct big {
    struct division {
        big quotient{};
        int steps = N;
    };
    int v = N;
    int sum() const
    {
        division d;
        return d.quotient.v + d.steps;
    }
};
int main()
{
    outer<int>::inner i;
    outer<int> o;
    big<5> b;
    return i.id + o.first.id + o.value == 83 && b.sum() == 10 ? 0 : 1;
}
