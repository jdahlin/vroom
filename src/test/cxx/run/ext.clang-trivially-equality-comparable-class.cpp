//% skip when=os:darwin why=Apple's layout of a base class's tail padding and of packed classes differs
/* [ext:clang_type_traits] __is_trivially_equality_comparable of a class:
   clang's answers */
struct E {};
struct U {
    int a;
    bool operator==(const U &) const;
};
struct F {
    int a;
    friend bool operator==(const F &, const F &);
};
union N {
    int a;
};
struct P {
    int a, b[2];
    bool operator==(const P &) const = default;
};
struct V {
    int a;
    friend bool operator==(V, V) = default;
};
struct Nested : P {
    P p;
    bool operator==(const Nested &) const = default;
};
struct Padded {
    char c;
    int i;
    bool operator==(const Padded &) const = default;
};
struct Floating {
    float f;
    bool operator==(const Floating &) const = default;
};
enum K { k };
struct Enumerated {
    K k;
    bool operator==(const Enumerated &) const = default;
};
struct Reference {
    int &r;
    bool operator==(const Reference &) const = default;
};
struct Member {
    U u;
    bool operator==(const Member &) const;
};
struct Spaceship {
    int a;
    bool operator==(const Spaceship &) const = default;
};
class PaddedBase {
    int i;
    char c;

  public:
    bool operator==(const PaddedBase &) const = default;
};
struct Filled : PaddedBase {
    char j[3];
    bool operator==(const Filled &) const = default;
};
template <class T> struct Holds {
    T t;
    bool operator==(const Holds &) const = default;
};
template <class T> struct FriendHolds {
    T t;
    friend bool operator==(const FriendHolds &, const FriendHolds &) = default;
};
template <class T>
constexpr bool trivial = __is_trivially_equality_comparable(T);
/* Filled's j sits in PaddedBase's tail padding on Itanium's layout, which the
   Microsoft one does not reuse */
static_assert(!trivial<PaddedBase> && trivial<Filled>);
static_assert(trivial<Holds<int>> && !trivial<Holds<float>> &&
              !trivial<Holds<int &>> && trivial<Holds<int[4]>>);
static_assert(trivial<FriendHolds<int>> && !trivial<FriendHolds<float>>);
static_assert(!trivial<E> && !trivial<U> && !trivial<F> && !trivial<N>);
static_assert(trivial<P> && trivial<V> && trivial<Nested>);
static_assert(!trivial<Padded> && !trivial<Floating> && trivial<Enumerated>);
static_assert(!trivial<Reference> && !trivial<Member> && trivial<Spaceship> && trivial<int>);
int main()
{
    return trivial<U>;
}
