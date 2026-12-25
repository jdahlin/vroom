/* cxx-run-flags: -std=c++17 */
/* [temp.inst]/3: the implicit instantiation of a class does not instantiate the
   initializers of its inline static data members, which here need a class that
   is not complete yet (WebKit's HashMap<K, Entry> in a member of Entry) */
template <class V> struct Pair {
    V value{};
};
template <class V> struct Table {
    static constexpr int size = sizeof(Pair<V>);
    static constexpr int doubled = size * 2;
    static inline int counter = size + 1;
    static constexpr int sizes[] = {size, doubled};
    struct Bucket {
        static constexpr int size = sizeof(Pair<V>) + 1;
    };
    Pair<V> *table = nullptr;
    Bucket bucket;
    int bytes() const { return doubled; }
};
struct Entry {
    long word;
    Table<Entry> children;
};
constexpr int entry = sizeof(Entry);
static_assert(Table<Entry>::doubled == 2 * entry);

/* one never named may be ill-formed */
template <class T> struct Unused {
    static constexpr int value = T::none;
    static constexpr int used = 3;
};

/* an explicit instantiation defines them all */
template <class T> struct Explicit {
    static constexpr T one = 1;
    static inline T two = one + 1;
};
int before = Explicit<int>::one;
template struct Explicit<int>;
template struct Explicit<long>;

/* and a specialization of the member replaces the initializer */
template <class T> struct Special {
    static inline int value = T::none;
};
template <> inline int Special<int>::value = 7;

int main()
{
    Entry e{};
    if (e.children.bytes() != 2 * entry || Table<Entry>::counter != entry + 1)
        return 1;
    if (Table<Entry>::sizes[1] != 2 * entry ||
        Table<Entry>::Bucket::size != entry + 1 ||
        e.children.bucket.size != entry + 1)
        return 2;
    if (Unused<int>::used != 3 || before != 1 || Explicit<long>::two != 2)
        return 3;
    const int *address = &Table<Entry>::size;
    if (*address != entry || Special<int>::value != 7)
        return 4;
    return 0;
}
