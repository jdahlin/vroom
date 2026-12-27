/* [temp.mem.class]/1, [temp.dep.type]/6: a type named in a member class that
   is declared in the template and defined after its use.  Boost.Histogram's
   indexed_range */
template <class T> struct Range {
    class Iterator;
    class Accessor
    {
        using Pointer = const typename Iterator::Data *;
        Pointer data;

      public:
        Accessor(Pointer p) : data(p) {}
        int read() const { return data->index; }
    };
    class Iterator
    {
        friend class Accessor;
        struct Data {
            T index;
        };
        Data data;

      public:
        Iterator(T i) : data{i} {}
        Accessor operator*() const { return Accessor(&data); }
    };
};

int main()
{
    Range<int>::Iterator i(5);
    return (*i).read() - 5;
}
