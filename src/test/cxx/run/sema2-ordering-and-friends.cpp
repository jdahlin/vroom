/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.func.order]/3 members beside non-members, [over.over]/5 by
   constraints, [expr.static.cast]/3 of a bit-field, [class.dtor] through
   operator->, friend allocation functions, typeof of dependent expressions */
extern "C" int printf(const char *, ...);
extern "C" void *malloc(decltype(sizeof 0));
extern "C" void free(void *);

template <class T> concept True = true;

struct Member {
    template <class T> int operator-(T) { return 1; }
    template <True T> int operator+(T) volatile { return 1; }
};
template <True T> int operator-(Member &&, T) { return 2; }
template <class T> int operator+(volatile Member &, T) { return 2; }

template <class T> struct Box {
    template <True U> bool operator==(const Box<U> &) const { return true; }
};
template <class U> bool operator==(const Box<int> &, const Box<U> &)
{
    return false;
}

template <class T> constexpr int chosen(T) { return 1; }
template <class T> requires(sizeof(T) == 4) constexpr int chosen(T)
{
    return 2;
}
constexpr auto address = &chosen<int>;
static_assert(address(0) == 2);

struct Bits {
    int n : 4;
    int whole;
};

int destroyed;
struct Counted {
    int value;
    ~Counted() { destroyed++; }
};
struct Handle {
    Counted *held;
    Counted *operator->() { return held; }
};

struct Tag {
};
void *operator new(decltype(sizeof 0), Tag);
void operator delete(void *, Tag);
class Pool
{
    static int made;
    friend void *operator new(decltype(sizeof 0), Tag);
    friend void operator delete(void *, Tag);

  public:
    static int count() { return made; }
};
int Pool::made;
void *operator new(decltype(sizeof 0) size, Tag)
{
    Pool::made++;
    return malloc(size);
}
void operator delete(void *p, Tag) { free(p); }

template <class T> T value();
template <class A, class B> struct Common {
    typedef __typeof(true ? value<A>() : value<B>()) type;
};
template <class T> int copied(T &object)
{
    __typeof(*&object) copy = object;
    copy++;
    return copy - object;
}

template <class T> struct Converts {
    T value;
    operator typename T::R() { return value.r; }
    int twice() { return operator T::R() * 2; }
};
struct Seven {
    using R = int;
    int r = 7;
};

union WithUnion {
    union {
        int n;
    };
    constexpr WithUnion() = default;
};
struct Plain {
    int n;
};
struct Befriends {
    friend constexpr WithUnion::WithUnion() noexcept;
    friend constexpr Plain::Plain() noexcept;
    friend constexpr Plain::Plain(const Plain &) noexcept;
};

template <typename...> concept Any = true;
template <typename...> struct List {
};
template <typename... Ts> Any<Ts...> auto length(List<Ts...>)
{
    return static_cast<int>(sizeof...(Ts));
}
template Any<> auto length<>(List<>);
template Any<int> auto length<int>(List<int>);

struct Read {
    ~Read() {}
    int k;
};
volatile Read read_object;

int main()
{
    int number = 0;
    volatile Member member;
    printf("%d %d\n", Member() - &number, member + 1);
    printf("%d\n", Box<int>() == Box<int *>());
    Bits bits{.n = 5, .whole = 6};
    const int &copy = static_cast<int &&>(bits.n);
    int &&same = static_cast<int &&>(bits.whole);
    bits.whole = 2;
    printf("%d %d\n", copy, same);
    void *storage = operator new(sizeof(Counted), Tag());
    Handle handle{static_cast<Counted *>(storage)};
    handle->~Counted();
    handle->Counted::~Counted();
    operator delete(storage, Tag());
    printf("%d %d\n", destroyed, Pool::count());
    static_assert(__is_same(Common<int, long>::type, long));
    printf("%d %d\n", copied(number), Converts<Seven>().twice());
    printf("%d %d\n", length(List<>()), length(List<int>()));
    read_object;
}
