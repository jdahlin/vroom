/* a chain whose links may be anything stays EntityIndex: not reported */
template <class Tag> struct TableIndex {
    unsigned value;
};
struct EntityTag;
using EntityIndex = TableIndex<EntityTag>;
template <class T> struct OwnedArray {
    const T *begin() const
    {
        return nullptr;
    }
    const T *end() const
    {
        return nullptr;
    }
};

unsigned count_mixed(const OwnedArray<EntityIndex> &mixed)
{
    unsigned n = 0;
    for (EntityIndex e : mixed)
        n += e.value;
    return n;
}
