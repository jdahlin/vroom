struct Id {
    Id() {}
    Id(const Id &) = delete;
    unsigned long index;
};
template <class T> struct Facet {
    static Id id;
};
template <class T> Id Facet<T>::id;

unsigned long set(unsigned long value)
{
    Facet<int>::id.index = value;
    return Facet<int>::id.index;
}
