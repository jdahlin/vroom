//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* vtest-expect exit=0
   [dcl.array]/1: an array's bound is any std::size_t value there can be
   an object of; the types, their sizes and what is deduced from them */
using size_t = decltype(sizeof 0);
constexpr size_t elements = size_t{1} << 40;
using Wide = char[elements];
static_assert(sizeof(Wide) == elements);
static_assert(sizeof(int[elements]) == 4 * elements);
static_assert(sizeof(char[3][elements]) == 3 * elements);
static_assert(alignof(int[elements]) == alignof(int));
static_assert(!__is_same(Wide, char[elements + 1]));
static_assert(!__is_same(Wide, char[1]) && __is_same(Wide, char[elements]));
static_assert(__is_same(const Wide, const char[elements]));

struct Holds {
    char bytes[elements];
    int after;
};
static_assert(sizeof(Holds) == elements + 4);
static_assert(__builtin_offsetof(Holds, after) == elements);

template <class T> struct Bound;
template <class T, size_t N> struct Bound<T[N]> {
    static constexpr size_t value = N;
};
static_assert(Bound<Wide>::value == elements);
static_assert(Bound<Wide[7]>::value == 7);
template <size_t N> struct Made {
    using Type = short[N];
};
static_assert(sizeof(Made<elements + 3>::Type) == 2 * (elements + 3));
/* [temp.deduct]/8: one too large for an object is no type */
template <size_t N> constexpr bool possible(char (*)[N]) { return true; }
template <size_t N> constexpr bool possible(...) { return false; }
static_assert(possible<elements>(nullptr));
static_assert(!possible<(size_t{1} << 61)>(nullptr));

template <class T, size_t N> size_t deduced(T (&)[N]) { return N; }

int main()
{
    Wide *volatile none = nullptr;
    Wide *array = none;
    /* (pointer arithmetic by whole arrays and by elements) */
    if (reinterpret_cast<size_t>(array + 1) != elements)
        return 1;
    if (reinterpret_cast<size_t>(&(*array)[elements - 1]) != elements - 1)
        return 2;
    if (deduced(*array) != elements)
        return 3;
    Holds *volatile holds = nullptr;
    if (reinterpret_cast<size_t>(&holds->after) != elements)
        return 4;
    return 0;
}
