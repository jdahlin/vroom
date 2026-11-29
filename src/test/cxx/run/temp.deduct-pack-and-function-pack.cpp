// [temp.deduct.call]/1 with [temp.deduct.type]/2: a pack deduced from
// another parameter and from a function parameter pack, the same in both
template <class... T> struct Label {
};
template <class T> struct Node {
};

template <class... T> int bind(Label<T...> *, Node<T> *...nodes)
{
    return sizeof...(nodes);
}

struct Assembler {
    template <class... T> int bind(Label<T...> *, Node<T> *...nodes)
    {
        return sizeof...(nodes);
    }
    int bind(Label<> *) { return 10; }
};

int main()
{
    Label<int, char, int> three;
    Label<> none;
    Node<int> i;
    Node<char> c;
    Assembler a;
    return bind(&three, &i, &c, &i) + bind(&none) +
           a.bind(&three, &i, &c, &i) + a.bind(&none) - 16;
}
