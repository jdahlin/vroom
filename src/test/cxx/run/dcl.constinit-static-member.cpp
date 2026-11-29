// [dcl.constinit]: a static data member declared constinit, defined in or out
// of its class, with or without an initializer, is statically initialized:
// a constructor that runs before main finds its value and what it stores
// stays.
struct Setup {
    constexpr Setup() = default;
    unsigned long base = -1ul;
    unsigned long mask = 0;
    int pair[2] = {3, 4};
};
struct Pair {
    int a, b;
    constexpr Pair(int x) : a(x), b(x * 2) {}
};
struct Space {
    constinit static Setup setup_;
    static const Setup other_;
    static constinit Pair pair_;
    static constinit int *address_;
    static inline constinit Setup inline_;
    static constinit inline Pair in_class_{21};
    static constinit const int constant_ = 9;
    static int later_;
};
extern int early;
struct Early {
    Early()
    {
        early = int(Space::setup_.base == -1ul) + Space::setup_.pair[1] +
                Space::pair_.b + *Space::address_ + Space::inline_.pair[0] +
                Space::in_class_.b + Space::later_;
        Space::setup_.mask = 5;
        Space::pair_.a = 100;
        Space::inline_.mask = 6;
    }
} constructed_first;
int early;
int target = 11;
constexpr int seven() { return 7; }
constinit Setup Space::setup_;
constinit Pair Space::pair_(8);
int *Space::address_ = &target;
constinit int Space::later_ = seven();
template <class T> struct Box {
    static constinit T value;
    static constinit inline T twice{2};
};
template <class T> constinit T Box<T>::value{13};
constinit Setup global;
constinit Pair global_pair(3);
int main() {
    if (early != 1 + 4 + 16 + 11 + 3 + 42 + 7)
        return 1;
    if (Space::setup_.mask != 5 || Space::pair_.a != 100 ||
        Space::inline_.mask != 6)
        return 2;
    if (Box<int>::value != 13 || Box<long>::twice != 2)
        return 3;
    return global.pair[0] != 3 || global_pair.b != 6 || Space::constant_ != 9;
}
