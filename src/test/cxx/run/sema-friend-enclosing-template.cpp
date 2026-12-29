/* [class.friend]/2, [temp.friend]: a member class of a template befriends the
   class around it by its injected-class-name: each specialization is the
   friend, and so are its member classes' declarations.  Boost.Histogram's
   indexed_range */
template <class T> struct Range {
    class Iterator;
    class Accessor {
    public:
        class Inner {
            using pointer = const typename Iterator::Data *;
            pointer at;

        public:
            Inner(pointer p) : at(p) {}
            int read() const { return at->value; }
        };
    };
    class Iterator {
        struct Data {
            T value;
        };
        Data data{static_cast<T>(7)};
        friend struct Range;

    public:
        int other = 1;
    };
    int first() { return typename Accessor::Inner(&iterator.data).read(); }
    Iterator iterator;
};

int main()
{
    Range<int> ints;
    Range<char> chars;
    return ints.first() + chars.first() - 14;
}
