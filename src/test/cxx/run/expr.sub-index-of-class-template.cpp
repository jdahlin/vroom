// [expr.sub]/2, [temp.inst]/2: an index of a class template's specialization that nothing has instantiated yet is
// converted by its conversion function (Boost.PropertyMap's shared_array_property_map, Boost.Graph's dfs_cc).
template <class T> struct Index {
    T value;
    operator const T &() const { return value; }
};
template <class T> struct Pointer {
    T *first;
    operator T *() const { return first; }
};

int by_index(int *p, const Index<unsigned long> &i)
{
    return p[i];
}
int by_index_first(int *p, const Index<short> &i)
{
    return i[p];
}
int by_pointer(const Pointer<int> &p)
{
    return p[2];
}

int main()
{
    int numbers[] = {1, 2, 4, 8};
    return by_index(numbers, {3}) != 8 || by_index_first(numbers, {1}) != 2 ||
           by_pointer({numbers}) != 4;
}
