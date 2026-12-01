// [dcl.spec.auto]/12: a class template's member function with a placeholder
// return type, called where a member template of its name is a candidate too.
template <class T, int = 0> struct span;

template <class T> struct span<T, 0> {
    span(T *d, unsigned long n) : data(d), size(n) {}
    template <int, int> auto sub();
    auto sub(unsigned long n) { return span(data + n, size - n); }
    T *data;
    unsigned long size;
};

int main()
{
    char text[] = "abc";
    span<char> s(text, 3);
    s = s.sub(1);
    return s.size == 2 && *s.data == 'b' ? 0 : 1;
}
