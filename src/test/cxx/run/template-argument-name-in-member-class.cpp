/* [temp.arg]/2: a template argument that is a name the parser did not know
   for a type is a type-id: a member class defined outside its class
   template naming another in its base-clause (V8's
   SegmentedTable::ReverseWriteIterator) */
extern "C" int printf(const char *, ...);

template <typename I> struct reversed {
    using iterator = I;
};

template <typename E> struct Table {
    class Write;
    class Reverse;
};

template <typename E> class Table<E>::Write {
  public:
    E value = 3;
};

template <typename E> class Table<E>::Reverse : public reversed<Write> {
  public:
    using Base = reversed<Write>;
    E get()
    {
        typename Base::iterator w;
        return w.value;
    }
};

int main()
{
    Table<int>::Reverse r;
    printf("%d\n", r.get());
    return 0;
}
