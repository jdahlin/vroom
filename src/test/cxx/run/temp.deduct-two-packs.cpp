// [temp.deduct.call]/1: <class... T, class... Args>, the function parameter
// pack's elements deduce the pack its pattern names, not the first one
template <class... T> struct Label {
};

struct Assembler {
    template <class... T, class... Args>
    int jump(Label<T...> *, Args... args)
    {
        return sizeof...(T) * 10 + sizeof...(args) + sizeof...(Args);
    }
};

int main()
{
    Label<long> one;
    Label<> none;
    Label<int, int> two;
    Assembler a;
    return a.jump(&one, 1) + a.jump(&none) * 100 + a.jump(&two, 'c', 2L) +
           a.jump(&one) - 46;
}
