// [dcl.spec.auto]/12: a class template's member function with a placeholder
// return type, called where a member template of its name is a candidate too,
// through a member access and unqualified inside the class.
template <class T, int = 0> struct span;

template <class T> struct span<T, 0> {
    span(T *d, unsigned long n) : data(d), size(n) {}
    template <int, int> auto sub();
    auto sub(unsigned long n) { return span(data + n, size - n); }
    unsigned long skipped_size(unsigned long n) { return sub(n).size; }
    T *data;
    unsigned long size;
};

template <class T> struct holder {
    template <int> auto first();
    auto first(int v) { return holder{v}; }
    int twice() { return first(value).value * 2; }
    int value;
};

int main()
{
    char text[] = "abc";
    span<char> s(text, 3);
    if (s.skipped_size(2) != 1 || holder<int>{4}.twice() != 8)
        return 1;
    s = s.sub(1);
    return s.size == 2 && *s.data == 'b' ? 0 : 2;
}
