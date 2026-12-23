/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/2: a member access in a template's body completes the nested
   class of the specialization before it names the member */
template <class V> struct Cache {
    struct Entry {
        V value;
    };
    struct Other {
        V value;
    };
    V *by_pointer(Entry *e)
    {
        return &e->value;
    }
    V &by_reference(Other &o)
    {
        return o.value;
    }
};

int main()
{
    Cache<int> cache;
    Cache<int>::Entry *none = nullptr;
    Cache<int>::Other other{3};
    if (none)
        return *cache.by_pointer(none);
    return cache.by_reference(other) - 3;
}
