// [temp.param]/4, /6, /8, /17: non-type template parameters declared with
// ptr-operators, parentheses, suffixes and packs of each.
extern "C" int printf(const char *, ...);
namespace std
{ // as libc++'s: the compiler fills in the pointer and the length
template <class E> class initializer_list
{
    const E *begin_;
    decltype(sizeof 0) size_;

  public:
    constexpr initializer_list() noexcept : begin_(nullptr), size_(0) {}
    constexpr decltype(sizeof 0) size() const noexcept { return size_; }
    constexpr const E *begin() const noexcept { return begin_; }
    constexpr const E *end() const noexcept { return begin_ + size_; }
};
} // namespace std

int g1 = 1, g2 = 20;
int *p1 = &g1, *p2 = &g2;
int arr[3] = {100, 200, 300};
int twice(int x) { return 2 * x; }
int thrice(int x) { return 3 * x; }
struct S {
    int m;
    int k;
    int f(int x) { return x + m; }
};
int S::*pm = &S::k;

template <int &...R> struct refs {
    static int sum() { return (0 + ... + R); }
};
template <int &R> struct ref {
    static void set(int v) { R = v; }
};
template <const int &...R> struct crefs {
    static int sum() { return (0 + ... + R); }
};
template <int *...P> struct pointers {
    static int sum() { return (0 + ... + *P); }
};
template <int *const *volatile P> struct deep {
    static int get() { return **P; }
};
template <int (*F)(int)> struct call {
    static int get() { return F(5); }
};
template <int (&F)(int)> struct call_ref {
    static int get() { return F(6); }
};
template <int (*...F)(int)> struct calls {
    static int get() { return (0 + ... + F(7)); }
};
template <int (&...F)(int)> struct call_refs {
    static int get() { return (0 + ... + F(8)); }
};
template <int F(int)> struct adjusted_function {
    static int get() { return F(9); }
};
template <int A[3]> struct adjusted_array {
    static int get() { return A[1]; }
};
template <int (&A)[3]> struct array_ref {
    static int get() { return A[2] + (int)sizeof(A); }
};
template <int (*A)[3]> struct array_pointer {
    static int get() { return (*A)[0]; }
};
template <int (&...A)[3]> struct array_refs {
    static int get() { return (0 + ... + A[0]); }
};
template <int S::*M> struct member {
    static int get(S s) { return s.*M; }
};
template <int S::*...M> struct members {
    static int get(S s) { return (0 + ... + (s.*M)); }
};
template <int (S::*F)(int)> struct member_function {
    static int get(S s) { return (s.*F)(1); }
};
template <int S::*&R> struct member_pointer_ref {
    static int get(S s) { return s.*R; }
};
template <int &...Barrier, typename T> T barrier(T t) { return t + 1; }

// V8's JoinedStringViews: a pack of references to class objects
struct view {
    const char *p;
    int n;
    constexpr int size() const { return n; }
};
static constexpr view hello{"hello", 5};
static constexpr view world{"world!", 6};
template <const view &...strs> struct joined {
    static constexpr int total() { return (1 + ... + strs.size()); }
    static int first()
    {
        int sum = 0;
        for (auto v : std::initializer_list<view>{strs...})
            sum = sum * 256 + v.p[0];
        return sum;
    }
};
template <const view &...strs> int sizes() { return (0 + ... + strs.size()); }
template <const int &...R> int values() { return (0 + ... + R); }
template <int *...P> int pointees() { return (0 + ... + *P); }

int main()
{
    ref<g2>::set(21);
    printf("%d %d %d\n", refs<g1, g2>::sum(), refs<>::sum(),
           crefs<g1, g2, g1>::sum());
    printf("%d %d\n", pointers<&g1, &g2>::sum(), deep<&p2>::get());
    printf("%d %d %d %d %d\n", call<twice>::get(), call_ref<thrice>::get(),
           calls<twice, &thrice>::get(), call_refs<twice, thrice>::get(),
           adjusted_function<twice>::get());
    printf("%d %d %d %d\n", adjusted_array<arr>::get(), array_ref<arr>::get(),
           array_pointer<&arr>::get(), array_refs<arr, arr>::get());
    S s{4, 5};
    printf("%d %d %d %d\n", member<&S::m>::get(s),
           members<&S::m, &S::k>::get(s), member_function<&S::f>::get(s),
           member_pointer_ref<pm>::get(s));
    printf("%d\n", barrier(41));
    static char buffer[joined<hello, world>::total()];
    printf("%d %d %d\n", (int)sizeof(buffer), joined<hello, world>::first(),
           sizes<hello, world, hello>());
    printf("%d %d\n", values<g1, g2>(), pointees<&g2, &g1>());
}
