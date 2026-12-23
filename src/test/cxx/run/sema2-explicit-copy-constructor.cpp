/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [over.match.ctor]/1: copy-initialization considers the converting
   constructors alone: an explicit constructor that would match better, a
   template's too, is left out; direct-initialization takes it */
template <class T> struct Span {
    T *data;
    int size;
    Span(T *data, int size) : data(data), size(size)
    {
    }
    template <class C> explicit Span(C &c) : data(c.data), size(100)
    {
    }
    template <class C> explicit Span(const C &c) : data(c.data), size(200)
    {
    }
    Span first(int count)
    {
        Span made(data, count);
        Span copy = made;
        return copy;
    }
};
struct Counted {
    int value;
    Counted(int value) : value(value)
    {
    }
    explicit Counted(Counted &other) : value(other.value + 10)
    {
    }
    Counted(const Counted &other) : value(other.value + 1)
    {
    }
};
int taken(Counted by_value)
{
    return by_value.value;
}

int main()
{
    int a[3];
    Span<int> span(a, 3);
    auto copy = span;
    auto first = span.first(2);
    Span<int> direct(span);
    if (copy.size != 3 || first.size != 2 || direct.size != 100)
        return 1;
    Counted one(1);
    Counted copied = one;
    Counted made(one);
    if (copied.value != 2 || made.value != 11 || taken(one) != 2)
        return 2;
    return 0;
}
