/* [temp.explicit]/10, [dcl.inline]/6: the static local variable of an explicitly
   instantiated function template is one object in the program, as its function
   and its guard are: weak, no local symbol */
struct Counted {
    Counted() : n(1) {}
    ~Counted() {}
    int n;
};
template <class T> int &number()
{
    static int n;
    return ++n;
}
template <class T> Counted &object()
{
    static Counted c;
    return c;
}
template <class T> struct Box {
    int &get()
    {
        static int kept;
        return kept;
    }
};
template int &number<short>();
template Counted &object<short>();
template struct Box<int>;

int main()
{
    number<short>();
    return number<short>() - 2 + object<short>().n - 1 + Box<int>().get();
}
