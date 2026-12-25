/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.friend]/1: a friend template-id with arguments, of a name that several
// function templates have: the declaration's type chooses one (WebKit's
// adoptRef, by pointer and by reference).
template <class T> struct Traits {};
template <class T, class U> class Pointer;
template <class T, class U> class Reference;
template <class T, class U = Traits<T>> Pointer<T, U> adopt(T *);
template <class T, class U = Traits<T>> Reference<T, U> adopt(T &);

template <class T, class U> class Pointer {
    friend Pointer adopt<T, U>(T *);
    enum Tag { Adopt };
    Pointer(T *p, Tag) : of(p) {}
    T *of;

  public:
    int value() const { return *of; }
};
template <class T, class U> class Reference {
    friend Reference adopt<T>(T &);
    enum Tag { Adopt };
    Reference(T &r, Tag) : of(r) {}
    T &of;

  public:
    int value() const { return of + 1; }
};
template <class T, class U> Pointer<T, U> adopt(T *p)
{
    return Pointer<T, U>(p, Pointer<T, U>::Adopt);
}
template <class T, class U> Reference<T, U> adopt(T &r)
{
    return Reference<T, U>(r, Reference<T, U>::Adopt);
}

/* the friend is the one of its type alone */
template <class T> class Only;
template <class T> int peek(Only<T> *);
template <class T> int peek(Only<T> &);
template <class T> class Only {
    friend int peek<T>(Only<T> *);
    int hidden = 7;
};
template <class T> int peek(Only<T> *p) { return p->hidden; }
template <class T> concept Seen = requires(T &t) { t.hidden; };
static_assert(!Seen<Only<int>>);

int main()
{
    int n = 3;
    Only<int> only;
    if (adopt(&n).value() != 3 || adopt(n).value() != 4)
        return 1;
    return peek(&only) - 7;
}
