/* [temp.pre]/6: a template shall not have C language linkage, but what an
   instantiation declares takes the linkage of the template's definition,
   not of the linkage-specification around the point of instantiation:
   libc++'s __wrap_iter friend operator templates, instantiated in the body
   of LLVM's extern "C" optMain */
extern "C" int printf(const char *, ...);

template <class I> struct Iterator {
    I at;
    template <class J>
    friend bool operator==(const Iterator &x, const Iterator<J> &y)
    {
        return x.at == y.at;
    }
    friend bool operator<(const Iterator &x, const Iterator &y)
    {
        return x.at < y.at;
    }
};

template <class T> struct Span {
    T *first;
    T *last;
    Iterator<T *> begin() const { return Iterator<T *>{first}; }
    Iterator<T *> end() const { return Iterator<T *>{last}; }
};

extern "C" int c_entry(int count)
{
    int values[4] = {1, 2, 3, 4};
    Span<int> s{values, values + count};
    int same = 0;
    if (s.begin() == s.begin())
        same = 1;
    int before = 0;
    if (s.begin() < s.end())
        before = 1;
    printf("%d %d\n", same, before);
    return 0;
}

int main() { return c_entry(4); }
