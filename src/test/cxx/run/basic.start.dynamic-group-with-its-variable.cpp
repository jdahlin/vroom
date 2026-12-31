/* cxx-run-units: basic.start.dynamic-group-with-its-variable-2.cpp */
/* [basic.start.dynamic]/1, [impl.clang]: the initializer of a specialization's
   static data member is in the member's COMDAT group, and the linker keeps the
   first unit's.  This one, first, does not need the member itself once its empty
   constructor and touch() are inlined; the other unit does. */
struct Id {
    Id() {}
    Id(const Id &) = delete;
    unsigned long index;
};
template <class T> struct Facet {
    static Id id;
};
template <class T> Id Facet<T>::id;

unsigned long set(unsigned long value);

static inline void touch(const Id &) {}

int main()
{
    touch(Facet<int>::id);
    return set(5) == 5 ? 0 : 1;
}
