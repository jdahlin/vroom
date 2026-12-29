// [class.virtual]/2, /5: whether a member function of a class template
// overrides a function of a base class is known once the template's
// arguments are, whatever `override`, `final` or `= 0` says before.
template <class T> struct Out {
    T *to;
};
struct Base {
    virtual int get(Out<int> *) { return 1; }
    virtual int get(Out<char> *) { return 2; }
    virtual int put(long, int) { return 3; }
    virtual int put(long, char) { return 4; }
    virtual ~Base() = default;
};
template <class P, class V> struct Storage final : Base {
    using Base::get;
    int get(Out<P> *) final { return 10; }
    int put(long, V) override { return 20; }
};
template <class V> struct Again : Base {
    int put(long, V) = 0;
};
struct Last : Again<char> {
    int put(long, char) override { return 30; }
};
template <class T> struct Writer {
    virtual ~Writer() = default;
    virtual int write(T entry, int &count) = 0;
    int write(T entry)
    {
        int count = 0;
        return write(entry, count) + count;
    }
    template <class C> static Writer<T> *from(C &&call)
    {
        struct Made : public Writer<T> {
            Made(C &&call) : Writer(), call(static_cast<C &&>(call)) {}
            int write(T entry, int &count) override
            {
                return call(entry, count);
            }
            C call;
        };
        return new Made(static_cast<C &&>(call));
    }
};

int main()
{
    Storage<char, int> storage;
    Base &base = storage;
    Out<int> ints{};
    Out<char> chars{};
    if (base.get(&ints) != 1 || base.get(&chars) != 10 ||
        storage.get(&ints) != 1)
        return 1;
    if (base.put(0L, 1) != 20 || base.put(0L, 'c') != 4)
        return 2;
    Last last;
    Base &other = last;
    if (other.put(0L, 1) != 3 || other.put(0L, 'c') != 30)
        return 3;
    Writer<long> *writer = Writer<long>::from([](long entry, int &count) {
        count = 5;
        return static_cast<int>(entry);
    });
    int written = writer->write(7);
    delete writer;
    return written != 12;
}
