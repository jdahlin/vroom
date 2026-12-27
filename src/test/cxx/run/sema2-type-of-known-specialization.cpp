/* [temp.dep.type]: in a template, a type named through a specialization whose
   arguments are known is no dependent type, though its declaration in that
   template is: no typename.  Boost.Graph's metric_tsp_approx, and a
   cv-qualifier after such a name, Boost.Iterator's indirect_iterator_test */
struct Graph {
    typedef int vertex;
};
template <class G> struct Traits {
    typedef typename G::vertex vertex;
};
template <class T> struct List {
    typedef T *iterator;
    T items[3] = {1, 2, 3};
    iterator begin() { return items; }
    iterator end() { return items + 3; }
};
template <class T> struct Set : T {
    struct iterator {
        typedef const T value_type;
    };
};
template <class T, class U> struct Same {
    static constexpr bool value = false;
};
template <class T> struct Same<T, T> {
    static constexpr bool value = true;
};

template <class T> int sum(T start)
{
    typedef Traits<Graph>::vertex Vertex;
    typedef List<Vertex> Container;
    Container c;
    int total = start;
    for (Container::iterator i = c.begin(); i != c.end(); ++i)
        total += *i;
    return total;
}

typedef Set<List<int>> Lists;

int main()
{
    typedef Same<Lists::iterator::value_type const, const List<int>> Constant;
    if (!Constant::value)
        return 1;
    return sum(4L) - 10;
}
