/* [class.temporary]/6: a temporary bound to a reference to one of its base
   class subobjects, directly or through bases and members of bases, lives
   as long as the reference (LLVM's SmallStringTest.GTestPrinter: a
   SmallString<1> bound to const SmallVectorImpl<char> &) */
int destroyed;
struct Empty {
    ~Empty()
    {
        destroyed++;
    }
};
struct Other {
    int s = 5;
};
struct Single : Empty {
    Single(int) {}
};
struct Second : Other, Empty {
    Second(int) {}
};
struct Middle : Empty {};
struct Deep : Other, Middle {
    Deep(int) {}
};
template <class T> struct Impl {
    T *p = nullptr;
    int n = 0;
    ~Impl()
    {
        destroyed++;
        p = nullptr;
    }
};
template <class T> struct Storage {
    T inline_[4];
};
template <class T, unsigned N> struct Vector : Impl<T>, Storage<T> {
    Vector()
    {
        this->p = this->inline_;
    }
};
template <unsigned N> struct String : Vector<char, N> {
    String(const char *s)
    {
        for (int i = 0; s[i]; i++)
            this->inline_[this->n++] = s[i];
    }
};
int check()
{
    int failures = 0;
    {
        const Empty &a = Single(1);
        const Empty &b = Second(2);
        const Empty &c = Deep(3);
        Empty &&d = Single(4);
        if (destroyed != 0)
            failures++;
    }
    if (destroyed != 4)
        failures++;
    {
        const Impl<char> &s = String<1>("foo");
        if (destroyed != 4 || s.n != 3 || !s.p || s.p[0] != 'f' ||
            s.p[2] != 'o')
            failures++;
    }
    if (destroyed != 5)
        failures++;
    return failures;
}
int main()
{
    return check();
}
