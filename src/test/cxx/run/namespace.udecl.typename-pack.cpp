/* cxx-run-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/20: the name a pack of typename using-declarators
   introduces is a typedef-name of the class instantiated;
   [ext:clang_using_declarator_attributes]: with using_if_exists a base
   without the member introduces nothing usable */
extern "C" int printf(const char *, ...);
#define IF_EXISTS __attribute__((using_if_exists))

struct Bytes {
    using unit = unsigned char;
};
struct AlsoBytes {
    typedef unsigned char unit;
    int size() const { return 3; }
};
struct Words {
    struct unit {
        int word;
    };
};

template <class... Bases> struct Store : Bases... {
    using typename Bases::unit...;
    unit held;
    unit *data() { return &held; }
    static constexpr int width = sizeof(unit);
    template <class T> unit made(T value) { return unit{value}; }
};

template <class Base> struct Sized : Base {
    using Base::size IF_EXISTS;
    int count() const
    {
        if constexpr (requires(const Base &b) { b.size(); })
            return size();
        return -1;
    }
};

int main()
{
    Store<Bytes, AlsoBytes> bytes{};
    Store<Words> words{};
    *bytes.data() = static_cast<unsigned char>(300);
    words.data()->word = 300;
    printf("%d %d\n", bytes.held, words.held.word);
    printf("%d %d\n", bytes.width, words.width);
    printf("%d\n", words.made(7).word);
    printf("%d %d\n", Sized<AlsoBytes>().count(), Sized<Bytes>().count());
}
