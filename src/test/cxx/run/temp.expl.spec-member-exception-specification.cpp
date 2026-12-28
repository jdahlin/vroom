/* [temp.expl.spec]/1, [except.spec]/4: an explicit specialization of a member
   whose exception specification depends on the class's arguments (Qt's
   QVariant::Reference<SequentialIterator>::operator QVariant); /8: a
   destructor without a noexcept-specifier has the implied one */
template <class T> struct Reference {
    static constexpr bool small = sizeof(T) == 1;
    Reference() noexcept(small);
    ~Reference() noexcept(sizeof(T) != 1) {}
    int value() const noexcept(small);
    operator int() const noexcept(small) { return 1; }
};

template <> Reference<char>::Reference() noexcept {}
template <> Reference<int>::Reference() {}
template <> Reference<int>::~Reference() {}
template <> int Reference<char>::value() const noexcept(Reference<char>::small)
{
    return 2;
}
template <> int Reference<int>::value() const { return 3; }
template <> Reference<int>::operator int() const { return 4; }

struct Plain {
    ~Plain();
};
struct Written {
    ~Written() noexcept;
};
struct Throwing {
    ~Throwing() noexcept(false);
};
struct Holds {
    Throwing part;
    ~Holds();
};
Plain::~Plain() noexcept {}
Written::~Written() {}
Throwing::~Throwing() noexcept(false) {}
Holds::~Holds() noexcept(false) {}

int main()
{
    Reference<char> c;
    Reference<int> i;
    Plain plain;
    Written written;
    Holds holds;
    static_assert(noexcept(c.value()) && !noexcept(i.value()));
    return c.value() == 2 && i.value() == 3 && i == 4 && c == 1 ? 0 : 1;
}
