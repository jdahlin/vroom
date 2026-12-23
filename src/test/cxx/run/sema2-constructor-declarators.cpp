/* [class.ctor]/1, [class.qual]/2: which declarators without a
   type-specifier declare a constructor: in the class, outside it, of
   templates, specializations and friends. */

struct Plain {
    int value;
    Plain();
    explicit Plain(int v);
    inline Plain(int a, int b) : value(a + b) {}
    constexpr Plain(char) noexcept : value(7) {}
    Plain(const Plain &) = default;
    ~Plain();
    operator int() const { return value; }
    explicit operator bool() const;
    struct Inner {
        int value;
        Inner(int v);
        ~Inner();
    };
};
static int destroyed;
Plain::Plain() : value(1) {}
Plain::Plain(int v) : value(v) {}
Plain::~Plain() { destroyed++; }
Plain::operator bool() const { return value != 0; }
Plain::Inner::Inner(int v) : value(v * 2) {}
Plain::Inner::~Inner() { destroyed += 10; }

/* the injected-class-name through a typedef-name of the class */
struct Named {
    int value;
    Named(int v);
};
typedef Named Alias;
Alias::Named(int v) : value(v + 1) {}

template <class T> struct Box {
    T value;
    Box();
    Box(T v);
    template <class U> Box(U a, T b);
    ~Box();
    struct Part {
        T value;
        Part(T v);
    };
};
template <class T> Box<T>::Box() : value(3) {}
template <class T> Box<T>::Box(T v) : value(v) {}
template <class T>
template <class U>
Box<T>::Box(U a, T b) : value(T(a) + b)
{
}
template <class T> Box<T>::~Box() { destroyed += 100; }
template <class T> (Box<T>::Part::Part)(T v) : value(v + 5) {}
template <> Box<char>::Box() : value(9) {}
template <> struct Box<bool> {
    int value;
    Box(int v);
};
Box<bool>::Box(int v) : value(v + 20) {}
template Box<long>::Box(long);

/* a friend constructor and destructor of another class */
class Secret
{
    static constexpr int hidden = 40;
    friend Named::Named(int);
    friend Plain::Inner::Inner(int);
    friend Plain::Inner::~Inner();
    friend struct Reader;
};
struct Reader {
    int value;
    Reader() : value(Secret::hidden) {}
};

int main()
{
    int bad = 0;
    {
        Plain a, b(5), c(2, 3), d('x'), e(b);
        bad |= a.value != 1 || b.value != 5 || c.value != 5 || d.value != 7;
        bad |= int(e) != 5 || !bool(a);
        Plain::Inner i(4);
        bad |= i.value != 8;
        bad |= Alias(1).value != 2;
        Box<int> f, g(4), h('\1', 2);
        bad |= f.value != 3 || g.value != 4 || h.value != 3;
        bad |= Box<int>::Part(1).value != 6;
        Box<char> j;
        bad |= j.value != 9 || Box<bool>(1).value != 21;
        bad |= Reader().value != 40;
    }
    bad |= (destroyed != 5 + 10 + 400) << 1;
    return bad;
}
