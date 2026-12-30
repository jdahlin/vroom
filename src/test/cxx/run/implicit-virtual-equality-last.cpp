/* [class.compare.default]/5, [impl.clang]: the operator== that a virtual
   defaulted <=> declares has the last place in the virtual table, behind the
   implicit destructor's, which [abi:vtable-components] puts behind the
   functions the class declares */
// std: c++20
namespace std
{
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator==(strong_ordering a, int) { return !a.v; }
    friend constexpr bool operator!=(strong_ordering a, int) { return a.v; }
};
inline constexpr strong_ordering strong_ordering::less{-1},
    strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
} // namespace std
int destroyed;
struct Primary {
    virtual int primary() { return 1; }
};
struct Destroyed {
    virtual ~Destroyed() { destroyed++; }
};
struct D : Primary, Destroyed {
    virtual int first() { return 2; }
    virtual std::strong_ordering operator<=>(const D &) const = default;
    virtual int second() { return 3; }
};
int main()
{
    D d;
    /* (primary, first, <=>, second, the destructor's two, ==) */
    using Entry = int (*)(void *);
    Entry *table = *reinterpret_cast<Entry **>(&d);
    if (table[0](&d) != 1 || table[1](&d) != 2 || table[3](&d) != 3)
        return 1;
#ifdef _WIN32
    /* (Microsoft's: the destructor is in the other base class's table) */
    return table[4] != table[2]; /* (both deleted: Primary has no <=>) */
#else
    /* (the complete object destructor: of an object made for it) */
    alignas(D) unsigned char room[sizeof(D)];
    D *made = reinterpret_cast<D *>(room);
    __builtin_memcpy(room, static_cast<void *>(&d), sizeof d);
#ifdef __wasm__
    /* ([impl.clang]: it returns `this` there, and a call through another type
       traps) */
    using Destructor = void *(*)(void *);
#else
    using Destructor = void (*)(void *);
#endif
    reinterpret_cast<Destructor>(table[4])(made);
    return destroyed != 1;
#endif
}
