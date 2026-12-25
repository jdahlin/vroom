/* a raw EntityIndex loop over a range of typed handles must be reported */
template <class Tag> struct TableIndex {
    unsigned value;
};
struct EntityTag;
using EntityIndex = TableIndex<EntityTag>;
namespace cplusplus::sema
{
struct Function {
    operator EntityIndex() const
    {
        return {};
    }
};
} // namespace cplusplus::sema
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

unsigned count_typed(const OwnedArray<cplusplus::sema::Function> &functions)
{
    unsigned n = 0;
    for (EntityIndex f : functions)
        n += f.value;
    return n;
}
