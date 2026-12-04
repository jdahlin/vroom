// A type trait that needs no complete class (__is_const, __is_pointer,
// __is_class, ...) does not instantiate a class template specialization,
// [temp.inst]/2: Holder<Incomplete> asked about before Incomplete is
// defined is instantiated only at its use after the definition (libc++'s
// pair<const Key, T> inside nlohmann::json's own basic_json); nor does
// one about an array of it.
struct Incomplete;

template <class T> struct Holder {
    T value;
};

static_assert(!__is_const(Holder<Incomplete>), "not const");
static_assert(!__is_volatile(Holder<Incomplete>), "not volatile");
static_assert(!__is_pointer(Holder<Incomplete>), "no pointer");
static_assert(!__is_rvalue_reference(Holder<Incomplete>), "no reference");
static_assert(__is_class(Holder<Incomplete>), "a class");
// of an array, the array's answer, the element not instantiated either
static_assert(!__is_empty(Holder<Incomplete>[2]), "no empty class");
static_assert(!__is_polymorphic(Holder<Incomplete>[]), "not polymorphic");
static_assert(!__is_final(Holder<Incomplete>[2]), "not final");
static_assert(__is_aggregate(Holder<Incomplete>[2]), "an aggregate");
static_assert(!__is_destructible(Holder<Incomplete>[]), "T[] is not");

struct Incomplete {
    int x;
};

int main()
{
    Holder<Incomplete> h{{7}};
    if (h.value.x != 7)
        return 1;
    return 0;
}
