/* diag-vxx-flags: -std=c++20 -Wno-dangling */
/* [class.base.init]/8, /11 and [impl.clang]: which temporaries bound in a
   constructor's initialization of a member are errors, and which
   std::initializer_list is no constant */
namespace std {
template <class E> class initializer_list {
    const E *first;
    decltype(sizeof 0) count;

  public:
    constexpr initializer_list() noexcept : first(nullptr), count(0) {}
};
} // namespace std
using List = std::initializer_list<int>;
struct L {
    L(char c);
    ~L();
};
struct H {
    const L &l;
};
struct O {
    H h;
};
struct D {
    List l;
};

/* accepted */
struct Accepted {
    H a = {'a'};
    H b{'a'};
    H c = H{'a'};
    H d = {H('a')};
    H e[1] = {{'a'}};
    O f = {{'a'}};
    D g = {{1, 2}};
    List h, i;
    D j;
    H k[1];
    Accepted() : h({1, 2}), i(List({1, 2})), j({1, 2}), k{H{'a'}} {}
};
constexpr List braced = List{1, 2};
struct Lacks {
    H h = {'a'};
    int x = 0;
};
struct FromDefaults {
    Lacks one, two[2];
    FromDefaults() : one{}, two{} {}
};
template <class T> struct Box {
    T t;
    Box() : t{} {}
};
Box<Lacks> box;

/* a default member initializer's */
struct Parenthesized {
    H h = H({'a'});
    Parenthesized() {}
};
struct FirstElement {
    H h = H('a');
    FirstElement() {}
};
struct Nested {
    O o = O(H{'a'});
    Nested() {}
};
struct Conditional {
    H h = true ? H{'a'} : *new H{'b'};
    Conditional() {}
};
struct Array {
    List l = {1, 2};
    Array() {}
};
struct NestedArray {
    D d = D({1, 2});
    NestedArray() {}
};
struct Implicit {
    H h = H('a');
} implicit;
template <class T> struct InTemplate {
    T h = 'a';
    InTemplate() {}
};
template struct InTemplate<const L &>;

/* a mem-initializer's */
struct Elements {
    H h[1];
    Elements() : h{{'a'}} {}
};
struct Lists {
    List l[1];
    Lists() : l{{1, 2}} {}
};
struct Base : H {};
struct OfBase {
    Base b;
    OfBase() : b{{'a'}} {}
};

/* no constants */
constexpr List direct({1, 2});
constexpr List copied = List({1, 2});
constexpr D member{List({1, 2})};

/* kept until the constructor is left, not longer, whatever temporaries its
   arguments have */
struct V {
    int v;
};
struct Kept {
    struct R {
        const V &v;
    } r = {V{7}};
    int x;
    constexpr Kept(const int &a) : x(a + r.v.v) {}
};
static_assert(Kept(5).x == 12);
constexpr Kept kept(5);
static_assert(Kept(5).r.v.v == 7);
struct KeptImplicitly {
    Kept::R r = {V{7}};
    KeptImplicitly() = default;
};
constexpr KeptImplicitly implicitly;
