// [stmt.ambig]/1, [class.qual]: S::name x; in a block, S a specialization
// whose base is its template argument, so its member types are the base's
// (absl::flat_hash_set<...>::iterator it = s.find(k) in RE2)
struct Base {
    typedef long size_type;
    struct Iterator {
        int v;
    };
    Iterator find(int k) { return {k}; }
};
template <class B> struct Set : B {};
class Cache {
    typedef Set<Base> Table;
    Table table;

  public:
    int lookup(int k);
};
int Cache::lookup(int k)
{
    Table::Iterator it = table.find(k);
    Table::size_type n = 2;
    return it.v + int(n);
}
int main()
{
    Cache c;
    if (c.lookup(3) != 5)
        return 1;
    return 0;
}
